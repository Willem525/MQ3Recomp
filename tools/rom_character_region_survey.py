"""Propose named color regions across a local ROM pose catalog.

The output is private and unverified. It cannot be passed directly to the
runtime profile encoder. Reviewed masks and differential tests remain required.
"""

from __future__ import annotations

import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
from typing import Hashable, Iterable, Mapping

from character_frames import ensure_private_output, read_capture, render_region
from rom_character_graphics import animation_dependencies
from rom_character_preview import make_pose_snapshot, pose_history
from rom_character_region_tracking import (Region, connected_matches,
                                           extract_regions, match_regions,
                                           reference_regions, region_distance,
                                           suggest_shades_from_palette)
from rom_character_sections import observed_pose_predecessors_from_graphs


Observation = tuple[tuple[int, int], list[int], list[Hashable | None]]


def _parse_review_annotations(data: dict, rom_hash: str,
                              type_number: int, label: str) -> dict:
    """Validate ROM-bound private positive or negative clicked regions."""
    if (not isinstance(data, dict) or data.get("format") != 1 or
            data.get("rom_sha256") != rom_hash or
            data.get("type") != type_number or
            not isinstance(data.get("poses"), list)):
        raise ValueError("negative annotations do not match the ROM form")
    result: dict[tuple[int, int], list[tuple[tuple[int, int], str]]] = defaultdict(list)
    seen = set()
    for item in data["poses"]:
        if (not isinstance(item, dict) or set(item) !=
                {"animation", "frame", "select", label} or
                type(item["animation"]) is not int or item["animation"] < 0 or
                type(item["frame"]) is not int or item["frame"] < 0 or
                not isinstance(item["select"], list) or len(item["select"]) != 2 or
                any(type(value) is not int or value < 0 for value in item["select"]) or
                not isinstance(item[label], str) or not item[label]):
            raise ValueError("invalid region review annotation")
        key = (item["animation"], item["frame"])
        point = tuple(item["select"])
        identity = (key, point, item[label])
        if identity in seen:
            raise ValueError("duplicate region review annotation")
        seen.add(identity)
        result[key].append((point, item[label]))
    return dict(result)


def parse_negative_annotations(data: dict, rom_hash: str,
                               type_number: int) -> dict:
    """Validate clicked regions known not to belong to a named part."""
    return _parse_review_annotations(data, rom_hash, type_number, "not_part")


def parse_positive_annotations(data: dict, rom_hash: str,
                               type_number: int) -> dict:
    """Validate clicked regions independently reviewed as a named part."""
    return _parse_review_annotations(data, rom_hash, type_number, "part")


def propose_regions(observations: Iterable[Observation], width: int, height: int,
                    shades: set[int], reference_pose: tuple[int, int],
                    clicks: Mapping[str, tuple[int, int]],
                    link_distance: Mapping[str, float] | None = None,
                    temporal_audit: bool = False,
                    part_groups: Mapping[str, str] | None = None,
                    negative_annotations: Mapping[tuple[int, int],
                                                  list[tuple[tuple[int, int], str]]] | None = None,
                    anchor_shades: set[int] | None = None,
                    positive_annotations: Mapping[tuple[int, int],
                                                  list[tuple[tuple[int, int], str]]] | None = None,
                    constrain_positives: bool = False) -> dict:
    """Match only from clicked prototypes; source keys audit reused pixels."""
    records = list(observations)
    if not records or len({key for key, _, _ in records}) != len(records):
        raise ValueError("observations are missing or duplicated")
    if any(len(palette) != width * height or len(sources) != width * height
           for _, palette, sources in records):
        raise ValueError("invalid observation dimensions")
    seed_record = next((record for record in records
                        if record[0] == reference_pose), None)
    if seed_record is None:
        raise ValueError("reference pose is missing")
    _, seed_palette, seed_sources = seed_record
    if anchor_shades is not None and (not anchor_shades or
                                      any(type(value) is not int or not 1 <= value <= 255
                                          for value in anchor_shades)):
        raise ValueError("invalid actor anchor shades")
    if anchor_shades and not any(value in anchor_shades for value in seed_palette):
        raise ValueError("reference pose has no actor anchor")
    seed_regions = extract_regions(seed_palette, width, height, shades,
                                   anchor_shades)
    prototypes = reference_regions(seed_regions, clicks)
    part_groups = part_groups or {}
    if (any(name not in prototypes or not isinstance(part, str) or not part
            for name, part in part_groups.items())):
        raise ValueError("part group names an unknown sector or empty part")
    parts = {part_groups.get(name, name) for name in prototypes}
    by_pose = {key: (palette, sources) for key, palette, sources in records}
    if any(key not in by_pose for key in (positive_annotations or {})):
        raise ValueError("positive review names an unknown pose")
    if constrain_positives and not positive_annotations:
        raise ValueError("reviewed matching needs positive annotations")
    negative_keys: dict[str, set[Hashable]] = defaultdict(set)
    negative_regions = 0
    for key, annotations in (negative_annotations or {}).items():
        if key not in by_pose:
            raise ValueError("negative region names an unknown pose")
        palette, sources = by_pose[key]
        candidates = extract_regions(palette, width, height, shades,
                                     anchor_shades)
        for point, part in annotations:
            if part not in parts or not isinstance(point, tuple) or len(point) != 2:
                raise ValueError("negative region names an invalid part or point")
            region = next((region for region in candidates if point in region.pixels), None)
            if region is None:
                raise ValueError("negative review point misses a candidate region")
            keys = {sources[y * width + x] for x, y in region.pixels}
            if None in keys:
                raise ValueError("negative region has no supported source key")
            negative_keys[part].update(keys)
            negative_regions += 1
    seed_keys = {
        name: {seed_sources[y * width + x] for x, y in next(
            region.pixels for region in seed_regions if point in region.pixels)}
        for name, point in clicks.items()
    }
    if any(None in keys for keys in seed_keys.values()):
        raise ValueError("reference region has no source key")
    if link_distance and any(name not in prototypes for name in link_distance):
        raise ValueError("link distance names an unknown sector")
    selected_by_name: dict[str, dict[tuple[int, int], Region]] = {
        name: {} for name in prototypes}
    owners: dict[Hashable, set[str]] = defaultdict(set)
    unselected: set[Hashable] = set()
    exposure = []
    unselected_regions = []
    negative_conflicts: set[Hashable] = set()
    negative_proposals: Counter[str] = Counter()
    anchor_missing_poses = 0
    positive_exact = 0
    positive_mismatches = []
    entries = []

    def require_review(region: dict, reason: str) -> None:
        region["review_required"] = True
        region.setdefault("review_reasons", []).append(reason)

    for key, palette, sources in records:
        candidates = extract_regions(palette, width, height, shades,
                                     anchor_shades)
        anchor_missing = bool(anchor_shades and not any(
            value in anchor_shades for value in palette))
        anchor_missing_poses += anchor_missing
        tracking = dict(prototypes)
        if temporal_audit and key[1] > 0:
            for name in prototypes:
                previous = selected_by_name[name].get((key[0], key[1] - 1))
                if previous is not None:
                    tracking[name] = previous.features
        reviewed = []
        fixed = {}
        for point, part in (positive_annotations or {}).get(key, []):
            if (part not in parts or not isinstance(point, tuple) or len(point) != 2 or
                    any(type(value) is not int for value in point)):
                raise ValueError("positive review names an invalid part or point")
            reviewed_index = next((index for index, region in enumerate(candidates)
                                   if point in region.pixels), None)
            if reviewed_index is None:
                raise ValueError("positive review point misses a candidate region")
            reviewed.append((point, part, reviewed_index))
            if constrain_positives:
                names = [name for name in prototypes
                         if part_groups.get(name, name) == part]
                if len(names) != 1 or (names[0] in fixed and
                                       fixed[names[0]] != reviewed_index):
                    raise ValueError("reviewed anchor needs a unique sector")
                fixed[names[0]] = reviewed_index
        matched = match_regions(prototypes, candidates, fixed)
        temporal_matched = (match_regions(tracking, candidates, fixed)
                            if temporal_audit else matched)
        selected_indices = {index for index in matched.values() if index is not None}
        entry = {"animation": key[0], "frame": key[1], "regions": {}}
        pose_mismatches: set[str] = set()
        for point, part, reviewed_index in reviewed:
            if any(index == reviewed_index and part_groups.get(name, name) == part
                   for name, index in matched.items()):
                positive_exact += 1
            else:
                pose_mismatches.add(part)
                positive_mismatches.append({"animation": key[0], "frame": key[1],
                                            "part": part, "select": list(point)})
        pose_selected: set[Hashable] = set()
        pose_unselected: set[Hashable] = set()
        for name, index in matched.items():
            if index is None:
                entry["regions"][name] = {"status": "proposed_absent"}
                if temporal_matched[name] != index:
                    require_review(entry["regions"][name],
                                   "temporal_disagreement")
                continue
            region = candidates[index]
            selected_by_name[name][key] = region
            own_distance = region_distance(prototypes[name], region.features)
            alternatives = [region_distance(prototype, region.features)
                            for other, prototype in prototypes.items()
                            if other != name]
            region_keys = {sources[y * width + x] for x, y in region.pixels}
            keys_by_index: dict[int, set[Hashable]] = defaultdict(set)
            for x, y in region.pixels:
                position = y * width + x
                keys_by_index[palette[position]].add(sources[position])
            if None in region_keys:
                raise ValueError("proposed visible region has no source key")
            for source in region_keys:
                owners[source].add(part_groups.get(name, name))
            forbidden = region_keys & negative_keys[part_groups.get(name, name)]
            pose_selected.update(region_keys)
            entry["regions"][name] = {
                "status": "proposed",
                **({"reviewed_anchor": True} if name in fixed else {}),
                "area": len(region.pixels),
                "seed": list(min(region.pixels, key=lambda point: (point[1], point[0]))),
                "bounds": [min(x for x, _ in region.pixels),
                           min(y for _, y in region.pixels),
                           max(x for x, _ in region.pixels),
                           max(y for _, y in region.pixels)],
                "aspect_log": round(region.features.aspect, 6),
                "reference_distance": round(own_distance, 6),
                **({"tracking_distance": round(region_distance(
                    tracking[name], region.features), 6)}
                   if temporal_audit else {}),
                "nearest_other_distance": (round(min(alternatives), 6)
                                           if alternatives else None),
                "source_keys": sorted(region_keys),
                "source_keys_by_index": {str(index): sorted(keys)
                                         for index, keys in sorted(keys_by_index.items())},
            }
            if forbidden:
                negative_conflicts.update(forbidden)
                negative_proposals[name] += 1
                require_review(entry["regions"][name],
                               "reviewed_negative_conflict")
            if alternatives and min(alternatives) <= own_distance:
                require_review(entry["regions"][name],
                               "assigned_to_non_nearest_sector")
            if temporal_matched[name] != index:
                require_review(entry["regions"][name],
                               "temporal_disagreement")
        for index, region in enumerate(candidates):
            if index not in selected_indices:
                region_keys = {sources[y * width + x] for x, y in region.pixels
                               if sources[y * width + x] is not None}
                unselected.update(region_keys)
                pose_unselected.update(region_keys)
                unselected_regions.append((key, region, region_keys))
        if 0 < len(candidates) < len(prototypes):
            for region in entry["regions"].values():
                require_review(region, "fewer_candidates_than_sectors")
        if anchor_missing:
            for region in entry["regions"].values():
                require_review(region, "actor_anchor_missing")
        for name, region in entry["regions"].items():
            if part_groups.get(name, name) in pose_mismatches:
                require_review(region, "reviewed_positive_mismatch")
        entries.append(entry)
        exposure.append((key, pose_selected, pose_unselected))
    if link_distance:
        by_key = {(entry["animation"], entry["frame"]): entry for entry in entries}
        for name, threshold in link_distance.items():
            reached = connected_matches(selected_by_name[name], reference_pose,
                                        threshold)
            for key in selected_by_name[name]:
                if key not in reached:
                    require_review(by_key[key]["regions"][name],
                                   "disconnected_from_reference")
    conflicts = {key for key, names in owners.items()
                 if len(names) > 1 or key in unselected}
    conflict_reasons = {
        "multiple_parts": sum(len(names) > 1 for names in owners.values()),
        "selected_and_unselected": sum(key in unselected for key in owners),
        "both": sum(len(names) > 1 and key in unselected
                    for key, names in owners.items()),
    }
    part_pairs = Counter(tuple(sorted(names)) for names in owners.values()
                         if len(names) > 1)
    remaining = set(conflicts)
    priority = []
    while remaining:
        best = max(exposure, key=lambda item: len((item[1] | item[2]) & remaining))
        touched = (best[1] | best[2]) & remaining
        if not touched:
            break
        priority.append({"animation": best[0][0], "frame": best[0][1],
                         "conflicting_keys": len(touched)})
        remaining.difference_update(touched)
    reuse_candidates = []
    for key, region, keys in unselected_regions:
        supported = Counter(next(iter(owners[source]))
                            for source in keys if len(owners[source]) == 1)
        if not supported:
            continue
        ambiguous = sum(len(owners[source]) > 1 for source in keys)
        suggested = (next(iter(supported))
                     if len(supported) == 1 and not ambiguous else None)
        contradicted = bool(suggested and keys & negative_keys[suggested])
        reuse_candidates.append({
            "animation": key[0], "frame": key[1],
            "seed": list(min(region.pixels, key=lambda pixel: (pixel[1], pixel[0]))),
            "source_keys": len(keys), "supported_keys": sum(supported.values()),
            "suggested_part": None if contradicted else suggested,
            "reviewed_negative_conflict": contradicted,
            "ambiguous_keys": ambiguous,
        })
    reuse_candidates.sort(key=lambda item: item["supported_keys"], reverse=True)
    for entry in entries:
        for region in entry["regions"].values():
            if region.get("status") == "proposed" and any(
                    key in conflicts for key in region["source_keys"]):
                require_review(region, "source_key_conflict")
    review_counts = {name: sum(bool(entry["regions"][name].get("review_required"))
                               for entry in entries)
                     for name in prototypes}
    seed_source_reuse = {}
    for name, keys in seed_keys.items():
        matched_pixels = 0
        poses_with_matches = 0
        for key, palette, sources in records:
            if key == reference_pose:
                continue
            hits = sum(color in shades and source in keys
                       for color, source in zip(palette, sources))
            matched_pixels += hits
            poses_with_matches += hits > 0
        seed_source_reuse[name] = {
            "other_poses": len(records) - 1,
            "poses_with_matches": poses_with_matches,
            "matched_pixels": matched_pixels,
        }
    return {"reference": {"animation": reference_pose[0], "frame": reference_pose[1],
                          "clicks": {name: list(point) for name, point in clicks.items()},
                          "shades": sorted(shades),
                          "tracking": "idle_with_temporal_audit" if temporal_audit else "idle",
                          "part_groups": {name: part_groups.get(name, name)
                                          for name in prototypes},
                          "actor_anchor_shades": sorted(anchor_shades or []),
                          "reviewed_positive_anchors": constrain_positives,
                          "link_distance": dict(link_distance or {})},
            "coverage": {"proposed_poses": len(entries),
                         "conflicting_source_keys": len(conflicts),
                         "conflict_reasons": conflict_reasons,
                         "conflict_part_pairs": [
                             {"parts": list(names), "source_keys": count}
                             for names, count in sorted(part_pairs.items())],
                         "conflict_review_poses": len(priority),
                         "conflict_review_priority": priority[:20],
                         "unselected_reuse_candidates": len(reuse_candidates),
                         "reuse_review_priority": reuse_candidates[:20],
                         "negative_review_regions": negative_regions,
                         "negative_conflicting_source_keys": len(negative_conflicts),
                         "negative_conflicting_proposals": dict(negative_proposals),
                         "positive_review_regions": positive_exact + len(positive_mismatches),
                         "positive_exact_matches": positive_exact,
                         "positive_mismatches": positive_mismatches,
                         "actor_anchor_missing_poses": anchor_missing_poses,
                         "review_required": review_counts,
                         "seed_source_reuse": seed_source_reuse,
                         "verified": False},
            "conflicts": sorted(conflicts), "poses": entries}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--pose-catalog", required=True, type=Path)
    parser.add_argument("--type", required=True, type=int)
    parser.add_argument("--palette-capture", required=True, type=Path)
    parser.add_argument("--idle-animation", required=True, type=int)
    parser.add_argument("--idle-frame", required=True, type=int)
    parser.add_argument("--shade", type=int, action="append")
    parser.add_argument("--auto-shades", action="store_true",
                        help="suggest neighboring OBJ shades from the first seed")
    parser.add_argument("--link-distance", nargs=2, action="append",
                        metavar=("NAME", "DISTANCE"),
                        help="flag matches outside the named seed's pose graph")
    parser.add_argument("--seed", nargs=3, action="append", required=True,
                        metavar=("NAME", "X", "Y"))
    parser.add_argument("--temporal-audit", action="store_true",
                        help="flag assignments that differ from the preceding frame")
    parser.add_argument("--part", nargs=2, action="append",
                        metavar=("SECTOR", "PART"),
                        help="group disconnected reference regions into one part")
    parser.add_argument("--negative-annotations", type=Path,
                        help="private clicked regions known to exclude a part")
    parser.add_argument("--positive-annotations", type=Path,
                        help="private clicked regions reviewed as a named part")
    parser.add_argument("--constrain-positive-annotations", action="store_true",
                        help="experimentally fix single-sector reviewed assignments")
    parser.add_argument("--actor-anchor-shade", type=int, action="append",
                        help="exploratory largest connected anchor for actor-relative geometry")
    parser.add_argument("--observed-graph", type=Path, action="append")
    parser.add_argument("--variant-catalog", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    if bool(args.observed_graph) != bool(args.variant_catalog):
        parser.error("--observed-graph and --variant-catalog must be supplied together")
    if bool(args.shade) == args.auto_shades:
        parser.error("choose repeated --shade or --auto-shades")
    if args.constrain_positive_annotations and not args.positive_annotations:
        parser.error("--constrain-positive-annotations needs --positive-annotations")
    ensure_private_output(args.out)
    if args.negative_annotations:
        ensure_private_output(args.negative_annotations)
    if args.positive_annotations:
        ensure_private_output(args.positive_annotations)
    if args.out.exists():
        parser.error("output already exists")
    try:
        clicks = {name: (int(x), int(y)) for name, x, y in args.seed}
        if len(clicks) != len(args.seed) or any(not name or not name.isascii()
                                               for name in clicks):
            raise ValueError("section names must be distinct ASCII strings")
        parts = dict(args.part or [])
        if len(parts) != len(args.part or []):
            raise ValueError("part sector names must be distinct")
        links = {name: float(distance) for name, distance in
                 (args.link_distance or [])}
        if len(links) != len(args.link_distance or []):
            raise ValueError("link distance sector names must be distinct")
        rom = args.rom.read_bytes()
        rom_hash = hashlib.sha256(rom).hexdigest()
        negative = (parse_negative_annotations(
            json.loads(args.negative_annotations.read_text(encoding="utf-8")),
            rom_hash, args.type) if args.negative_annotations else None)
        positive = (parse_positive_annotations(
            json.loads(args.positive_annotations.read_text(encoding="utf-8")),
            rom_hash, args.type) if args.positive_annotations else None)
        graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
        catalog = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
        if graphics.get("rom_sha256") != rom_hash or catalog.get("rom_sha256") != rom_hash:
            raise ValueError("private catalogs do not match ROM")
        form = next(item for item in catalog["forms"] if item["type"] == args.type)
        bank = next(item for item in graphics["entries"]
                    if item["bank_offset"] == form["bank_offset"])
        palette = next(read_capture(args.palette_capture))[1].palette
        predecessors = (observed_pose_predecessors_from_graphs(
            [json.loads(path.read_text(encoding="utf-8"))
             for path in args.observed_graph],
            json.loads(args.variant_catalog.read_text(encoding="utf-8")),
            args.type, rom_hash) if args.observed_graph else {})
        animations = {item["number"]: item for item in form["animations"]}
        observations = []
        unresolved = []
        for animation in form["animations"]:
            for frame, dependency in enumerate(animation_dependencies(rom, bank, animation)):
                key = (animation["number"], frame)
                if dependency["requires_prior_animation"] and key not in predecessors:
                    unresolved.append({"animation": key[0], "frame": key[1],
                                       "status": "needs_prior_animation"})
                    continue
                pose = animation["poses"][frame]
                preceding = animations[predecessors[key]] if key in predecessors else None
                snapshot = make_pose_snapshot(
                    rom, bank, pose["descriptor_offset"], pose["graphic_pair"],
                    palette, preceding_pairs=pose_history(animation, frame, preceding))
                sources = [None] * (240 * 160)
                locations = [None] * (240 * 160)
                _, _, palette_map = render_region(snapshot, (0, 0, 240, 160),
                                                  source_map=sources,
                                                  location_map=locations)
                for position, location in enumerate(locations):
                    if location is None or location[0] >= 64 or location[2]:
                        sources[position] = None
                observations.append((key, palette_map, sources))
        if args.auto_shades:
            reference_map = next((indices for key, indices, _ in observations
                                  if key == (args.idle_animation, args.idle_frame)), None)
            if reference_map is None:
                raise ValueError("reference pose cannot be reconstructed")
            seed_indices = [reference_map[y * 240 + x]
                            for x, y in clicks.values()
                            if 0 <= x < 240 and 0 <= y < 160]
            if len(seed_indices) != len(clicks):
                raise ValueError("reference click is outside the GBA screen")
            shades = suggest_shades_from_palette(palette, seed_indices[0])
            if any(index not in shades for index in seed_indices):
                raise ValueError("reference clicks need separate shade families")
        else:
            shades = set(args.shade)
        report = propose_regions(observations, 240, 160, shades,
                                 (args.idle_animation, args.idle_frame), clicks,
                                 links, args.temporal_audit, parts, negative,
                                 set(args.actor_anchor_shade)
                                 if args.actor_anchor_shade else None, positive,
                                 args.constrain_positive_annotations)
        report.update({"format": 1, "rom_sha256": rom_hash,
                       "type": args.type, "form": bank.get("label"),
                       "unresolved_poses": unresolved})
    except (ValueError, KeyError, StopIteration) as error:
        parser.error(str(error))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"private unverified region proposals: {args.out}")
    print(report["coverage"], "needs_prior_animation", len(unresolved))


if __name__ == "__main__":
    main()
