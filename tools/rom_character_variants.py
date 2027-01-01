"""Catalog candidate retained-OBJ states for locally indexed animation poses.

Only explicit, complete single-animation predecessors are rendered. An
incomplete predecessor remains unresolved because earlier history may supply
its missing tiles. This private diagnostic cannot establish transition
reachability and never exports graphics, palettes or tile bytes.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

from character_frames import ensure_private_output, read_capture, render_region
from rom_character_graphics import (animation_dependencies,
                                    preceding_frame_state_groups,
                                    retained_state_space)
from rom_character_preview import make_pose_snapshot, pose_history


def analyze_dependent_pose(rom: bytes, bank: dict, form: dict,
                           animation: dict, frame: int,
                           palette: bytes | None = None,
                           max_states: int = 10000) -> dict:
    """Return complete candidate states and leave longer histories explicit."""
    grouped = preceding_frame_state_groups(rom, bank, form, animation, frame)
    pose = animation["poses"][frame]
    entry = {"animation": animation["number"], "frame": frame,
             "graphic_pair": pose["graphic_pair"],
             "descriptor_offset": pose["descriptor_offset"],
             "required_tiles": grouped["required_tiles"],
             "incomplete_predecessors": grouped["incomplete_predecessors"],
             "complete_groups": []}
    space = retained_state_space(rom, bank, form, grouped["required_tiles"],
                                 max_states=max_states)
    entry["arbitrary_history_overapproximation"] = {
        "explored_states": len(space.states),
        "complete_states_seen": len(space.complete),
        "truncated": space.truncated, "limit": max_states}
    by_number = {candidate["number"]: candidate
                 for candidate in form["animations"]}
    for group in grouped["complete_groups"]:
        variant = dict(group)
        if palette is not None:
            predecessor = by_number[group["predecessors"][0]]
            snapshot = make_pose_snapshot(
                rom, bank, pose["descriptor_offset"], pose["graphic_pair"],
                palette, preceding_pairs=pose_history(animation, frame, predecessor))
            sources = [None] * (240 * 160)
            locations = [None] * (240 * 160)
            image, _, _ = render_region(snapshot, (0, 0, 240, 160),
                                        source_map=sources, location_map=locations)
            provenance = bytearray()
            unsupported = visible = 0
            for position, (source, location) in enumerate(zip(sources, locations)):
                if source is None:
                    continue
                fingerprint, pixel, color256 = source
                provenance += struct.pack("<IQBB", position, fingerprint,
                                          pixel, int(color256))
                visible += 1
                unsupported += location[0] >= 64 or location[2]
            variant.update({
                "visual_sha256": hashlib.sha256(image.tobytes()).hexdigest(),
                "visible_sources_sha256": hashlib.sha256(provenance).hexdigest(),
                "visible_pixels": visible,
                "unsupported_pixels": unsupported})
        entry["complete_groups"].append(variant)
    return entry


def analyze_catalog(rom: bytes, graphics: dict, catalog: dict,
                    palettes: dict[int, bytes],
                    max_states: int = 10000) -> dict:
    rom_hash = hashlib.sha256(rom).hexdigest()
    if graphics.get("rom_sha256") != rom_hash or catalog.get("rom_sha256") != rom_hash:
        raise ValueError("ROM hash does not match the private catalogs")
    banks = {bank["bank_offset"]: bank for bank in graphics["entries"]}
    result = {"format": 1, "rom_sha256": rom_hash, "forms": []}
    for form in catalog["forms"]:
        bank = banks[form["bank_offset"]]
        entries = []
        for animation in form["animations"]:
            for frame, dependency in enumerate(animation_dependencies(rom, bank, animation)):
                if dependency["requires_prior_animation"]:
                    entries.append(analyze_dependent_pose(
                        rom, bank, form, animation, frame,
                        palettes.get(form["type"]), max_states))
        result["forms"].append({"type": form["type"],
                                "form": form.get("label"),
                                "dependent_poses": entries})
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--pose-catalog", required=True, type=Path)
    parser.add_argument("--capture", nargs=2, action="append", default=[],
                        metavar=("TYPE", "F8_BIN"))
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--max-states", type=int, default=10000)
    args = parser.parse_args()
    ensure_private_output(args.out)
    if args.out.exists():
        parser.error("variant catalog output already exists")
    captures = {int(number): Path(path) for number, path in args.capture}
    if len(captures) != len(args.capture):
        parser.error("capture types must be distinct")
    try:
        palettes = {number: next(read_capture(path))[1].palette
                    for number, path in captures.items()}
        result = analyze_catalog(
            args.rom.read_bytes(),
            json.loads(args.graphics_index.read_text(encoding="utf-8")),
            json.loads(args.pose_catalog.read_text(encoding="utf-8")), palettes,
            args.max_states)
    except (KeyError, ValueError, StopIteration) as error:
        parser.error(str(error))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    for form in result["forms"]:
        poses = form["dependent_poses"]
        print(f"type {form['type']}: dependent poses {len(poses)}, "
              f"complete candidate states {sum(len(p['complete_groups']) for p in poses)}, "
              f"poses with incomplete predecessors "
              f"{sum(bool(p['incomplete_predecessors']) for p in poses)}, "
              f"arbitrary-history searches capped "
              f"{sum(p['arbitrary_history_overapproximation']['truncated'] for p in poses)}")
    print(f"private variant catalog: {args.out}")


if __name__ == "__main__":
    main()
