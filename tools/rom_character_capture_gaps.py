"""Find captured OBJ pixels next to a reviewed sector but lacking its rule.

The ROM, survey and capture remain private. Output contains counts and frame
numbers only. Adjacency is a diagnostic candidate, not a semantic assignment.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

from character_frames import read_capture, render_region
from rom_character_diff import match_snapshot
from rom_character_section_shades import decode_keys


def adjacent_gaps(sources: list, palette: list[int], objects: list,
                  actor_slots: set[int], selected_keys: set,
                  shades: set[int], width: int, height: int) -> tuple[int, set[int], int]:
    """Return selected pixels, neighboring unmapped pixels and all unmapped shades."""
    if (width <= 0 or height <= 0 or not shades or
            len(sources) != width * height or len(palette) != len(sources) or
            len(objects) != len(sources)):
        raise ValueError("invalid captured OBJ maps")
    selected = {i for i, key in enumerate(sources)
                if key in selected_keys and objects[i] in actor_slots}
    unmatched = {i for i, key in enumerate(sources)
                 if (key is not None and key not in selected_keys and
                     objects[i] in actor_slots and palette[i] in shades)}
    gaps = set()
    for position in selected:
        x, y = position % width, position // width
        for ny in range(max(0, y - 1), min(height, y + 2)):
            for nx in range(max(0, x - 1), min(width, x + 2)):
                neighbor = ny * width + nx
                if neighbor in unmatched:
                    gaps.add(neighbor)
    return len(selected), gaps, len(unmatched)


def audit_capture(rom: bytes, bank: dict, form: dict, survey: dict,
                  capture: Path, candidate_shades: set[int] | None = None) -> dict:
    selected_keys = set().union(*(decode_keys(pose)
                                  for pose in survey["poses"]))
    shades = set(survey["palette_indices"]) | (candidate_shades or set())
    if not selected_keys or not shades:
        raise ValueError("survey lacks sector source keys or palette shades")
    frames = matched = selected_pixels = adjacent_pixels = unmatched_pixels = 0
    first_gaps = []
    for _, snapshot in read_capture(capture):
        frames += 1
        match = match_snapshot(rom, bank, form, snapshot)
        if len(match.placements) != 1:
            continue
        placement = match.placements[0]
        slots = set(range(placement.oam_start,
                          placement.oam_start + placement.object_count))
        sources = [None] * (240 * 160)
        objects = [None] * len(sources)
        _, _, palette = render_region(snapshot, (0, 0, 240, 160),
                                      source_map=sources, object_map=objects)
        selected, gaps, unmatched = adjacent_gaps(
            sources, palette, objects, slots, selected_keys, shades, 240, 160)
        matched += 1
        selected_pixels += selected
        adjacent_pixels += len(gaps)
        unmatched_pixels += unmatched
        if gaps and len(first_gaps) < 12:
            first_gaps.append({"frame": frames - 1, "adjacent_unmapped_pixels": len(gaps)})
    return {"frames": frames, "uniquely_matched": matched,
            "selected_pixels": selected_pixels,
            "adjacent_unmapped_pixels": adjacent_pixels,
            "other_unmapped_shade_pixels": unmatched_pixels - adjacent_pixels,
            "first_gap_frames": first_gaps}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--graphics-index", type=Path, required=True)
    parser.add_argument("--pose-catalog", type=Path, required=True)
    parser.add_argument("--survey", type=Path, required=True)
    parser.add_argument("--capture", type=Path, action="append", required=True)
    parser.add_argument("--candidate-shade", type=int, action="append",
                        help="also inspect an unmapped adjacent rendered OBJ shade")
    args = parser.parse_args()
    try:
        rom = args.rom.read_bytes()
        rom_hash = hashlib.sha256(rom).hexdigest()
        graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
        catalog = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
        survey = json.loads(args.survey.read_text(encoding="utf-8"))
        if (any(item.get("rom_sha256") != rom_hash
                for item in (graphics, catalog, survey)) or
                survey.get("coverage", {}).get("complete") is not True):
            raise ValueError("ROM, catalogs or reviewed survey do not match")
        form = next(item for item in catalog["forms"]
                    if item["type"] == survey["type"] and item["label"] == survey["form"])
        bank = next(item for item in graphics["entries"]
                    if item["bank_offset"] == form["bank_offset"])
        if any(not 2 <= index <= 16 for index in args.candidate_shade or []):
            raise ValueError("candidate shade is outside OBJ bank zero")
        results = {str(path): audit_capture(
            rom, bank, form, survey, path, set(args.candidate_shade or []))
                   for path in args.capture}
    except (KeyError, OSError, StopIteration, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(results, sort_keys=True))


if __name__ == "__main__":
    main()
