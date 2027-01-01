"""Survey a named character section across private ROM animation poses.

The JSON contains ROM-derived pixel fingerprints and must remain in an ignored
build-* directory or outside the repository. The survey does not create an
installable profile when a pose or source-key assignment remains uncertain.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path

from character_frames import ensure_private_output, read_capture, render_region
from rom_character_graphics import animation_dependencies
from rom_character_preview import make_pose_snapshot, pose_history
from rom_character_sectors import survey_sector


def encode_key(key: tuple[int, int, bool]) -> list[str | int | bool]:
    fingerprint, pixel, color256 = key
    return [f"{fingerprint:016x}", pixel, color256]


def observed_pose_predecessors(graph: dict, variants: dict,
                               type_number: int, rom_hash: str) -> dict[tuple[int, int], int]:
    """Use only one complete retained-tile state per observed dependent pose."""
    if (graph.get("rom_sha256") != rom_hash or
            variants.get("rom_sha256") != rom_hash or
            graph.get("form_type") != type_number):
        raise ValueError("observed graph and variant catalog do not match the ROM form")
    form = next((item for item in variants.get("forms", [])
                 if item.get("type") == type_number), None)
    if form is None:
        raise ValueError("variant form is missing")
    poses = {(pose["animation"], pose["frame"]): pose
             for pose in form["dependent_poses"]}
    states = graph.get("dependent_transition_states")
    if not isinstance(states, dict):
        raise ValueError("observed graph lacks dependent transition states")
    candidates: dict[tuple[int, int], list[tuple[int, int]]] = defaultdict(list)
    blocked = set()
    for status, entries in (("resolved", states.get("resolved")),
                            ("unresolved", states.get("unresolved"))):
        if not isinstance(entries, list):
            raise ValueError("invalid dependent transition states")
        for entry in entries:
            key = (entry.get("animation"), entry.get("frame"))
            predecessor = entry.get("predecessor")
            if key not in poses or type(predecessor) is not int:
                raise ValueError("dependent transition names an invalid pose")
            if status == "unresolved":
                blocked.add(key)
                continue
            group_index = entry.get("complete_group")
            groups = poses[key]["complete_groups"]
            if (type(group_index) is not int or not 0 <= group_index < len(groups) or
                    predecessor not in groups[group_index]["predecessors"]):
                raise ValueError("dependent transition names an invalid retained state")
            candidates[key].append((group_index, predecessor))
    return {key: min(predecessor for _, predecessor in values)
            for key, values in candidates.items()
            if key not in blocked and len({group for group, _ in values}) == 1}


def observed_pose_predecessors_from_graphs(graphs: list[dict], variants: dict,
                                           type_number: int,
                                           rom_hash: str) -> dict[tuple[int, int], int]:
    """Combine independent replays, preserving conflicting retained states."""
    if not graphs:
        return {}
    states = {"resolved": [], "unresolved": []}
    for graph in graphs:
        observed_pose_predecessors(graph, variants, type_number, rom_hash)
        for status in states:
            states[status].extend(graph["dependent_transition_states"][status])
    combined = {"rom_sha256": rom_hash, "form_type": type_number,
                "dependent_transition_states": states}
    return observed_pose_predecessors(combined, variants, type_number, rom_hash)


def parse_pose_annotations(data: dict, rom_hash: str, type_number: int,
                           section: str) -> dict[tuple[int, int],
                                                  tuple[int, int] | tuple[tuple[int, int], ...] | None]:
    """Validate explicit private review decisions for uncertain poses."""
    if (data.get("format") != 1 or data.get("rom_sha256") != rom_hash or
            data.get("type") != type_number or data.get("section") != section or
            not isinstance(data.get("poses"), list)):
        raise ValueError("pose annotations do not match the ROM section")
    result = {}
    for entry in data["poses"]:
        if not isinstance(entry, dict) or set(entry) not in (
                {"animation", "frame", "select"},
            {"animation", "frame", "select_many"},
                {"animation", "frame", "absent"}):
            raise ValueError("invalid pose annotation")
        key = (entry["animation"], entry["frame"])
        if (any(type(value) is not int or value < 0 for value in key) or
                key in result):
            raise ValueError("duplicate or invalid pose annotation")
        if "absent" in entry:
            if entry["absent"] is not True:
                raise ValueError("invalid absent pose annotation")
            result[key] = None
        elif "select_many" in entry:
            coordinates = entry["select_many"]
            if (not isinstance(coordinates, list) or len(coordinates) < 2 or
                    any(not isinstance(point, list) or len(point) != 2 or
                        any(type(value) is not int or value < 0 for value in point)
                        for point in coordinates) or
                    len({tuple(point) for point in coordinates}) != len(coordinates)):
                raise ValueError("invalid multi-component pose selection")
            result[key] = tuple(tuple(point) for point in coordinates)
        else:
            coordinate = entry["select"]
            if (not isinstance(coordinate, list) or len(coordinate) != 2 or
                    any(type(value) is not int or value < 0
                        for value in coordinate)):
                raise ValueError("invalid pose selection coordinate")
            result[key] = tuple(coordinate)
    return result


def expand_annotations_by_visual(
    annotations: dict[tuple[int, int],
                      tuple[int, int] | tuple[tuple[int, int], ...] | None],
    inventory: dict, rom_hash: str, type_number: int
) -> dict[tuple[int, int],
          tuple[int, int] | tuple[tuple[int, int], ...] | None]:
    """Reuse a reviewed coordinate only for an identical full-pose image.

    Source keys are still resolved independently in each pose by the survey.
    Conflicting decisions about one visual image fail rather than guessing.
    """
    if inventory.get("rom_sha256") != rom_hash or inventory.get("type") != type_number:
        raise ValueError("part inventory does not match the ROM form")
    groups: dict[str, list[tuple[int, int]]] = defaultdict(list)
    pose_hashes = {}
    for entry in inventory.get("poses", []):
        key = (entry.get("animation"), entry.get("frame"))
        if key in pose_hashes or any(type(value) is not int or value < 0 for value in key):
            raise ValueError("duplicate or invalid inventory pose")
        if entry.get("status") != "rendered":
            continue
        visual = entry.get("visual_sha256")
        if not isinstance(visual, str) or len(visual) != 64:
            raise ValueError("rendered pose has no valid visual hash")
        pose_hashes[key] = visual
        groups[visual].append(key)
    if any(key not in pose_hashes for key in annotations):
        raise ValueError("annotation pose is missing from rendered inventory")
    decisions = {}
    for key, decision in annotations.items():
        visual = pose_hashes[key]
        if visual in decisions and decisions[visual] != decision:
            raise ValueError("conflicting annotations for identical poses")
        decisions[visual] = decision
    return {key: decisions[visual] for visual in decisions
            for key in groups[visual]}


def survey_rom_section(rom: bytes, graphics: dict, catalog: dict,
                       type_number: int, palette: bytes, name: str,
                       idle_animation: int, idle_frame: int,
                       seed_x: int, seed_y: int,
                       min_score: float = 10.0,
                       min_margin: float = 5.0,
                       predecessor_by_pose: dict[tuple[int, int], int] | None = None,
                       manual_by_pose: dict[tuple[int, int],
                                            tuple[int, int] | tuple[tuple[int, int], ...] | None] | None = None,
                       palette_indices: set[int] | None = None,
                       visual_inventory: dict | None = None
                       ) -> dict:
    rom_hash = hashlib.sha256(rom).hexdigest()
    if graphics.get("rom_sha256") != rom_hash or catalog.get("rom_sha256") != rom_hash:
        raise ValueError("ROM hash does not match the private catalogs")
    if not name or not name.isascii() or not all(c.isalnum() or c in "-_" for c in name):
        raise ValueError("section name must contain only ASCII letters, numbers, - or _")
    form = next((item for item in catalog["forms"] if item["type"] == type_number), None)
    if form is None:
        raise ValueError("character type is outside the pose catalog")
    bank = next((item for item in graphics["entries"]
                 if item["bank_offset"] == form["bank_offset"]), None)
    if bank is None:
        raise ValueError("character graphics bank is missing")
    idle = next((item for item in form["animations"]
                 if item["number"] == idle_animation), None)
    if idle is None or not 0 <= idle_frame < len(idle["poses"]):
        raise ValueError("idle pose is outside the animation catalog")
    if animation_dependencies(rom, bank, idle)[idle_frame]["requires_prior_animation"]:
        raise ValueError("idle pose needs an earlier animation state")
    predecessor_by_pose = predecessor_by_pose or {}
    animations = {item["number"]: item for item in form["animations"]}
    if any(predecessor not in animations or animation not in animations or
           not 0 <= frame < len(animations[animation]["poses"])
           for (animation, frame), predecessor in predecessor_by_pose.items()):
        raise ValueError("observed predecessor is outside the pose catalog")
    if any(not animation_dependencies(rom, bank, animations[animation])[frame]
           ["requires_prior_animation"]
           for animation, frame in predecessor_by_pose):
        raise ValueError("observed predecessor was assigned to an independent pose")

    def snapshot(animation: dict, frame: int):
        pose = animation["poses"][frame]
        predecessor = predecessor_by_pose.get((animation["number"], frame))
        return make_pose_snapshot(rom, bank, pose["descriptor_offset"],
                                  pose["graphic_pair"], palette,
                                  preceding_pairs=pose_history(
                                      animation, frame,
                                      animations[predecessor] if predecessor is not None else None))

    _, _, idle_palette = render_region(snapshot(idle, idle_frame), (0, 0, 240, 160))
    # The private renderer reserves zero for transparency and shifts OBJ colors
    # one step, so a 4bpp bank-zero pixel occupies map indices 2..16.
    if not 0 <= seed_x < 240 or not 0 <= seed_y < 160 or not 2 <= idle_palette[seed_y * 240 + seed_x] <= 16:
        raise ValueError("selected idle pixel must use 4bpp OBJ palette bank zero")
    if palette_indices is not None and (not palette_indices or
            idle_palette[seed_y * 240 + seed_x] not in palette_indices or
            any(type(index) is not int or not 2 <= index <= 16
                for index in palette_indices)):
        raise ValueError("palette indices must contain the seed and use OBJ bank zero")
    entries = []
    available = []
    for animation in form["animations"]:
        dependencies = animation_dependencies(rom, bank, animation)
        for frame, dependency in enumerate(dependencies):
            pose = animation["poses"][frame]
            entry = {"animation": animation["number"], "frame": frame,
                     "graphic_pair": pose["graphic_pair"],
                     "descriptor_offset": pose["descriptor_offset"]}
            predecessor = predecessor_by_pose.get((animation["number"], frame))
            if dependency["requires_prior_animation"] and predecessor is None:
                entry["status"] = "needs_prior_animation"
                entry["missing_tiles"] = dependency["requires_prior_animation"]
            else:
                if predecessor is not None:
                    entry["observed_predecessor"] = predecessor
                available.append((animation, frame, len(entries)))
            entries.append(entry)

    manual_by_pose = manual_by_pose or {}
    available_keys = {(animation["number"], frame)
                      for animation, frame, _ in available}
    expected_visuals = {}
    if visual_inventory is not None:
        if (visual_inventory.get("rom_sha256") != rom_hash or
                visual_inventory.get("type") != type_number):
            raise ValueError("part inventory does not match the ROM form")
        for entry in visual_inventory.get("poses", []):
            if entry.get("status") == "rendered":
                key = (entry["animation"], entry["frame"])
                if key in expected_visuals:
                    raise ValueError("duplicate rendered inventory pose")
                expected_visuals[key] = entry["visual_sha256"]
        if any(key not in expected_visuals for key in available_keys):
            raise ValueError("part inventory misses a reconstructed pose")
    if any(key not in available_keys for key in manual_by_pose):
        raise ValueError("pose annotation is outside reconstructed poses")
    manual_by_index = {index: manual_by_pose[(animation["number"], frame)]
                       for index, (animation, frame, _) in enumerate(available)
                       if (animation["number"], frame) in manual_by_pose}

    def observations():
        for animation, frame, _ in available:
            sources = [None] * (240 * 160)
            locations = [None] * (240 * 160)
            image, _, palette_map = render_region(snapshot(animation, frame),
                                                  (0, 0, 240, 160), source_map=sources,
                                                  location_map=locations)
            if (visual_inventory is not None and
                    hashlib.sha256(image.tobytes()).hexdigest() !=
                    expected_visuals[(animation["number"], frame)]):
                raise ValueError("part inventory visual differs from reconstructed pose")
            for index, location in enumerate(locations):
                if location is None or location[0] >= 64 or location[2]:
                    sources[index] = None
            yield palette_map, sources

    coverage = survey_sector(observations(), 240, 160, idle_palette,
                             seed_x, seed_y, expected_poses=len(entries),
                             min_score=min_score, min_margin=min_margin,
                             manual=manual_by_index,
                             palette_indices=palette_indices,
                             reviewed_only=palette_indices is not None)
    unresolved = set(coverage.unresolved_poses)
    for index, (_, _, entry_index) in enumerate(available):
        keys = coverage.selected_by_pose[index]
        entry = entries[entry_index]
        entry["status"] = ("ambiguous" if index in unresolved else
                           "selected" if keys else "absent")
        if keys:
            entry["source_keys"] = [encode_key(key) for key in sorted(keys)]
    return {"format": 1, "rom_sha256": rom_hash,
            "type": type_number, "form": bank.get("label"), "section": name,
            "idle": {"animation": idle_animation, "frame": idle_frame,
                     "x": seed_x, "y": seed_y},
            **({"palette_indices": sorted(palette_indices)}
               if palette_indices is not None else {}),
            "coverage": {"complete": coverage.complete,
                         "classified": coverage.classified_poses,
                         "absent": coverage.absent_poses,
                         "ambiguous": len(coverage.unresolved_poses),
                         "unreviewed": coverage.unreviewed_poses,
                         "needs_prior_animation": coverage.missing_poses,
                         "conflicting_source_keys": len(coverage.conflicting_keys)},
            "cues": coverage.cues,
            "conflicts": [encode_key(key) for key in sorted(coverage.conflicting_keys)],
            "manual_poses": [
                {"animation": animation, "frame": frame,
                 **({"absent": True} if coordinate is None else
                    {"select_many": [list(point) for point in coordinate]}
                    if coordinate and isinstance(coordinate[0], tuple) else
                    {"select": list(coordinate)})}
                for (animation, frame), coordinate in sorted(manual_by_pose.items())],
            "poses": entries}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--pose-catalog", required=True, type=Path)
    parser.add_argument("--type", required=True, type=int)
    parser.add_argument("--palette-capture", required=True, type=Path)
    parser.add_argument("--section", required=True)
    parser.add_argument("--idle-animation", required=True, type=int)
    parser.add_argument("--idle-frame", required=True, type=int)
    parser.add_argument("--seed-x", required=True, type=int)
    parser.add_argument("--seed-y", required=True, type=int)
    parser.add_argument("--palette-index", type=int, action="append",
                        help="include a shade in an 8-connected candidate region")
    parser.add_argument("--min-score", type=float, default=10.0)
    parser.add_argument("--min-margin", type=float, default=5.0)
    parser.add_argument("--observed-graph", type=Path, action="append")
    parser.add_argument("--variant-catalog", type=Path)
    parser.add_argument("--pose-annotations", type=Path)
    parser.add_argument("--part-inventory", type=Path,
                        help="reuse reviewed decisions for identical full-pose images")
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    if bool(args.observed_graph) != bool(args.variant_catalog):
        parser.error("--observed-graph and --variant-catalog must be supplied together")
    if args.part_inventory and not args.pose_annotations:
        parser.error("--part-inventory requires --pose-annotations")
    ensure_private_output(args.out)
    if args.out.exists():
        parser.error("section output already exists")
    try:
        palette = next(read_capture(args.palette_capture))[1].palette
        rom = args.rom.read_bytes()
        predecessors = (observed_pose_predecessors_from_graphs(
            [json.loads(path.read_text(encoding="utf-8"))
             for path in args.observed_graph],
            json.loads(args.variant_catalog.read_text(encoding="utf-8")),
            args.type, hashlib.sha256(rom).hexdigest())
            if args.observed_graph else None)
        annotations = (parse_pose_annotations(
            json.loads(args.pose_annotations.read_text(encoding="utf-8")),
            hashlib.sha256(rom).hexdigest(), args.type, args.section)
            if args.pose_annotations else None)
        inventory = None
        if args.part_inventory:
            inventory = json.loads(args.part_inventory.read_text(encoding="utf-8"))
            annotations = expand_annotations_by_visual(
                annotations, inventory,
                hashlib.sha256(rom).hexdigest(), args.type)
        result = survey_rom_section(
            rom,
            json.loads(args.graphics_index.read_text(encoding="utf-8")),
            json.loads(args.pose_catalog.read_text(encoding="utf-8")),
            args.type, palette, args.section, args.idle_animation,
            args.idle_frame, args.seed_x, args.seed_y,
            args.min_score, args.min_margin, predecessors, annotations,
            set(args.palette_index) if args.palette_index else None,
            inventory)
    except (ValueError, StopIteration) as error:
        parser.error(str(error))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(f"private section survey: {args.out}")
    print(result["coverage"])


if __name__ == "__main__":
    main()
