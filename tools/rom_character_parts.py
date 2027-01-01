"""Inventory every visible OBJ color component in a private pose catalog.

Each component is an unlabeled building block for a semantic part such as a
shield, staff or body. The output contains ROM-derived source fingerprints and
must remain in an ignored build-* directory or outside the repository. A
component is not assumed to be a complete part, and unresolved inherited
graphics states are explicitly marked rather than filled with guessed tiles.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

from character_frames import ensure_private_output, read_capture, render_region
from rom_character_graphics import animation_dependencies
from rom_character_preview import make_pose_snapshot, pose_history
from rom_character_sections import observed_pose_predecessors_from_graphs
from rom_character_sectors import atomic_components


def inventory_form(rom: bytes, bank: dict, form: dict, palette: bytes,
                   rom_hash: str,
                   predecessor_by_pose: dict[tuple[int, int], int] | None = None
                   ) -> tuple[dict, dict[str, int]]:
    stats = {"poses": 0, "rendered": 0, "needs_prior_animation": 0,
             "components": 0, "visible_pixels": 0, "unsupported_pixels": 0}
    entries = []
    for animation in form["animations"]:
        for frame, dependency in enumerate(animation_dependencies(rom, bank, animation)):
            pose = animation["poses"][frame]
            entry = {"animation": animation["number"], "frame": frame,
                     "graphic_pair": pose["graphic_pair"],
                     "descriptor_offset": pose["descriptor_offset"]}
            stats["poses"] += 1
            predecessor_number = (predecessor_by_pose or {}).get(
                (animation["number"], frame))
            if dependency["requires_prior_animation"] and predecessor_number is None:
                entry["status"] = "needs_prior_animation"
                entry["missing_tiles"] = dependency["requires_prior_animation"]
                stats["needs_prior_animation"] += 1
                entries.append(entry)
                continue
            preceding = None
            if predecessor_number is not None:
                preceding = next((item for item in form["animations"]
                                  if item["number"] == predecessor_number), None)
                if preceding is None:
                    raise ValueError("observed predecessor is outside this form")
                entry["observed_predecessor"] = predecessor_number
            snapshot = make_pose_snapshot(
                rom, bank, pose["descriptor_offset"], pose["graphic_pair"],
                palette, preceding_pairs=pose_history(animation, frame, preceding))
            sources = [None] * (240 * 160)
            locations = [None] * (240 * 160)
            objects = [None] * (240 * 160)
            image, _, indices = render_region(snapshot, (0, 0, 240, 160),
                                              source_map=sources, location_map=locations,
                                              object_map=objects)
            components = []
            for number, component in enumerate(atomic_components(indices, objects, 240, 160)):
                pixels = component.pixels
                keys = {sources[y * 240 + x] for x, y in pixels}
                if None in keys:
                    raise ValueError("visible OBJ pixel lacks source provenance")
                unsupported = sum(
                    indices[y * 240 + x] > 16 or locations[y * 240 + x][0] >= 64 or
                    locations[y * 240 + x][2] for x, y in pixels)
                stats["visible_pixels"] += len(pixels)
                stats["unsupported_pixels"] += unsupported
                components.append({
                    "id": number,
                    "mask_sha256": hashlib.sha256(bytes(
                        channel for x, y in sorted(pixels) for channel in (x, y)
                    )).hexdigest(),
                    "palette_index": component.palette_index,
                    "object_slot": component.object_slot,
                    "group": f"{component.object_slot}:{component.palette_index}",
                    "bounds": [min(x for x, _ in pixels), min(y for _, y in pixels),
                               max(x for x, _ in pixels) + 1, max(y for _, y in pixels) + 1],
                    "area": len(pixels),
                    "unsupported_pixels": unsupported,
                    "source_keys": [[f"{value:016x}", pixel, mode]
                                    for value, pixel, mode in sorted(keys)]})
            entry["status"] = "rendered"
            entry["visual_sha256"] = hashlib.sha256(image.tobytes()).hexdigest()
            entry["silhouette_sha256"] = hashlib.sha256(
                image.getchannel("A").tobytes()).hexdigest()
            entry["components"] = components
            stats["rendered"] += 1
            stats["components"] += len(components)
            entries.append(entry)
    return {"format": 1, "rom_sha256": rom_hash, "type": form["type"],
            "form": bank.get("label"), "poses": entries}, stats


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--pose-catalog", required=True, type=Path)
    parser.add_argument("--capture", nargs=2, action="append", required=True,
                        metavar=("TYPE", "F8_BIN"))
    parser.add_argument("--observed-graph", type=Path, action="append")
    parser.add_argument("--variant-catalog", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    ensure_private_output(args.out)
    if args.out.exists() and any(args.out.iterdir()):
        parser.error("part inventory output directory must be empty")
    rom = args.rom.read_bytes()
    graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
    catalog = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
    rom_hash = hashlib.sha256(rom).hexdigest()
    if graphics.get("rom_sha256") != rom_hash or catalog.get("rom_sha256") != rom_hash:
        parser.error("ROM hash does not match the private catalogs")
    forms = {form["type"]: form for form in catalog["forms"]}
    banks = {bank["bank_offset"]: bank for bank in graphics["entries"]}
    captures = {int(type_number): Path(filename) for type_number, filename in args.capture}
    if len(captures) != len(args.capture) or any(number not in forms for number in captures):
        parser.error("capture types must be distinct and present in the pose catalog")
    if bool(args.observed_graph) != bool(args.variant_catalog):
        parser.error("--observed-graph and --variant-catalog must be supplied together")
    if args.observed_graph and len(captures) != 1:
        parser.error("observed graphs require one form per inventory run")
    args.out.mkdir(parents=True, exist_ok=True)
    for type_number, capture in captures.items():
        try:
            palette = next(read_capture(capture))[1].palette
            form = forms[type_number]
            bank = banks[form["bank_offset"]]
            predecessors = (observed_pose_predecessors_from_graphs(
                [json.loads(path.read_text(encoding="utf-8"))
                 for path in args.observed_graph],
                json.loads(args.variant_catalog.read_text(encoding="utf-8")),
                type_number, rom_hash) if args.observed_graph else None)
            result, stats = inventory_form(rom, bank, form, palette, rom_hash,
                                           predecessors)
        except (KeyError, ValueError, StopIteration) as error:
            parser.error(str(error))
        output = args.out / f"type-{type_number:02}.json"
        output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        print(f"type {type_number}: {stats}")
    print(f"private part inventory: {args.out}")


if __name__ == "__main__":
    main()
