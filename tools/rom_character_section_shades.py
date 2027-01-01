"""Extend a private reviewed section to adjacent shades with a reuse audit.

Palette indices here are indices of the rendered OBJ map (one above the raw
4bpp nibble). The output contains ROM-derived fingerprints and stays private.
"""

from __future__ import annotations

import argparse
from copy import deepcopy
import hashlib
import json
from pathlib import Path

from character_frames import ensure_private_output, read_capture, render_region
from rom_character_diff import match_snapshot
from rom_character_preview import make_pose_snapshot, pose_history


def decode_keys(entry: dict) -> set[tuple[int, int, bool]]:
    return {(int(key[0], 16), key[1], key[2])
            for key in entry.get("source_keys", [])}


def adjacent_shade_positions(sources: list, palette: list[int],
                             selected: set[tuple[int, int, bool]],
                             shades: set[int], width: int, height: int) -> set[int]:
    if len(sources) != width * height or len(palette) != len(sources):
        raise ValueError("source and palette dimensions differ")
    candidate = set()
    for position, key in enumerate(sources):
        if key not in selected:
            continue
        x, y = position % width, position // width
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                nx, ny = x + dx, y + dy
                if 0 <= nx < width and 0 <= ny < height:
                    neighbor = ny * width + nx
                    if palette[neighbor] in shades and sources[neighbor] is not None:
                        candidate.add(neighbor)
    return candidate


def expand_reviewed_section(survey: dict, observations: list[tuple[list, list[int]]],
                            shades: set[int]) -> tuple[dict, set[tuple[int, int, bool]]]:
    poses = survey.get("poses", [])
    if (survey.get("coverage", {}).get("complete") is not True or
            len(poses) != len(observations) or not shades or
            any(type(index) is not int or not 2 <= index <= 16 for index in shades)):
        raise ValueError("section or requested shades are not fully reviewed")
    added_by_pose = []
    candidates = set()
    for pose, (sources, palette) in zip(poses, observations):
        if pose.get("status") not in ("selected", "absent"):
            raise ValueError("unclassified pose")
        selected = decode_keys(pose)
        if pose["status"] == "selected" and not selected:
            raise ValueError("selected pose has no source keys")
        positions = adjacent_shade_positions(sources, palette, selected,
                                             shades, 240, 160)
        added_by_pose.append(positions)
        candidates.update(sources[index] for index in positions)
    if not candidates:
        raise ValueError("no adjacent shade pixels found")
    # A tile pixel can be reused in another pose. Reject the whole expansion
    # unless every occurrence still belongs to the proposed section.
    for (sources, _), positions in zip(observations, added_by_pose):
        actual = {index for index, key in enumerate(sources) if key in candidates}
        if actual != positions:
            raise ValueError("source key is reused outside the adjacent section")
    expanded = deepcopy(survey)
    for pose, (sources, _), positions in zip(expanded["poses"], observations,
                                             added_by_pose):
        merged = decode_keys(pose) | {sources[index] for index in positions}
        if merged:
            pose["source_keys"] = [[f"{key[0]:016x}", key[1], key[2]]
                                   for key in sorted(merged)]
    expanded["palette_indices"] = sorted(set(expanded.get("palette_indices", [])) | shades)
    expanded["shade_extension"] = {"rendered_palette_indices": sorted(shades),
                                    "unique_source_keys": len(candidates),
                                    "visible_pixels": sum(map(len, added_by_pose))}
    return expanded, candidates


def survey_observations(rom: bytes, graphics: dict, catalog: dict,
                        survey: dict, palette: bytes) -> tuple[dict, dict, list]:
    if (survey.get("rom_sha256") != hashlib.sha256(rom).hexdigest() or
            graphics.get("rom_sha256") != survey["rom_sha256"] or
            catalog.get("rom_sha256") != survey["rom_sha256"]):
        raise ValueError("survey, catalogs and ROM do not match")
    form = next(item for item in catalog["forms"]
                if item["type"] == survey["type"] and item["label"] == survey["form"])
    bank = next(item for item in graphics["entries"]
                if item["bank_offset"] == form["bank_offset"])
    animations = {item["number"]: item for item in form["animations"]}
    expected = [(animation["number"], frame, pose["graphic_pair"],
                 pose["descriptor_offset"])
                for animation in form["animations"]
                for frame, pose in enumerate(animation["poses"])]
    if len(expected) != len(survey["poses"]):
        raise ValueError("survey omits ROM poses")
    observations = []
    for entry, identity in zip(survey["poses"], expected):
        if tuple(entry.get(key) for key in
                 ("animation", "frame", "graphic_pair", "descriptor_offset")) != identity:
            raise ValueError("survey pose differs from ROM pose")
        animation = animations[entry["animation"]]
        pose = animation["poses"][entry["frame"]]
        predecessor = animations.get(entry.get("observed_predecessor"))
        snapshot = make_pose_snapshot(rom, bank, pose["descriptor_offset"],
                                      pose["graphic_pair"], palette,
                                      preceding_pairs=pose_history(
                                          animation, entry["frame"], predecessor))
        sources = [None] * (240 * 160)
        _, _, indices = render_region(snapshot, (0, 0, 240, 160),
                                      source_map=sources)
        observations.append((sources, indices))
    return bank, form, observations


def audit_capture(rom: bytes, bank: dict, form: dict, capture: Path,
                  candidates: set[tuple[int, int, bool]], shades: set[int]
                  ) -> dict[str, int]:
    frames = checked = pixels = 0
    for _, snapshot in read_capture(capture):
        frames += 1
        match = match_snapshot(rom, bank, form, snapshot)
        if len(match.placements) != 1:
            raise ValueError("capture frame does not uniquely match the surveyed form")
        placement = match.placements[0]
        slots = set(range(placement.oam_start,
                          placement.oam_start + placement.object_count))
        sources = [None] * (240 * 160)
        objects = [None] * len(sources)
        _, _, indices = render_region(snapshot, (0, 0, 240, 160),
                                      source_map=sources, object_map=objects)
        for position, key in enumerate(sources):
            if key not in candidates:
                continue
            pixels += 1
            if objects[position] not in slots or indices[position] not in shades:
                raise ValueError("expanded shade reaches another object or palette index")
        checked += 1
    return {"frames": frames, "unique_matches": checked,
            "candidate_pixels": pixels}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--graphics-index", type=Path, required=True)
    parser.add_argument("--pose-catalog", type=Path, required=True)
    parser.add_argument("--palette-capture", type=Path, required=True)
    parser.add_argument("--survey", type=Path, required=True)
    parser.add_argument("--palette-index", type=int, action="append", required=True)
    parser.add_argument("--audit-capture", type=Path, action="append")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    ensure_private_output(args.out)
    if args.out.exists():
        parser.error("output already exists")
    try:
        rom = args.rom.read_bytes()
        graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
        catalog = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
        survey = json.loads(args.survey.read_text(encoding="utf-8"))
        palette = next(read_capture(args.palette_capture))[1].palette
        bank, form, observations = survey_observations(
            rom, graphics, catalog, survey, palette)
        shades = set(args.palette_index)
        expanded, candidates = expand_reviewed_section(survey, observations, shades)
        captures = [audit_capture(rom, bank, form, path, candidates, shades)
                    for path in args.audit_capture or []]
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(expanded, separators=(",", ":")) + "\n",
                            encoding="utf-8")
    except (KeyError, OSError, StopIteration, ValueError) as error:
        parser.error(str(error))
    print(expanded["shade_extension"], captures)


if __name__ == "__main__":
    main()
