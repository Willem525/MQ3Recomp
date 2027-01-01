"""Bound inherited OBJ tile contents without enumerating full VRAM states.

Each graphics pair writes only a prefix of two OBJ areas. A retained tile can
contain the last write from any earlier pair in the chosen banks. This tool
counts those possible 32-byte contents, including a conservative zero seed.
It prints counts only; ROM bytes and tile fingerprints remain in memory.
The bound does not prove that every listed history is reachable, nor that
other runtime writes to OBJ VRAM are impossible.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

from character_frames import read_capture
from rom_character_diff import match_snapshot
from rom_character_graphics import copy_pair, descriptor_tiles, loaded_tiles


def retained_tile_variants(rom: bytes, banks: list[dict],
                           tiles: set[int], include_zero: bool = True
                           ) -> dict[int, set[bytes]]:
    """Collect every known pair write to each requested physical 4bpp tile."""
    if not banks or any(type(tile) is not int or not 0 <= tile < 64
                        for tile in tiles):
        raise ValueError("invalid banks or retained OBJ tile indices")
    variants = {tile: ({bytes(32)} if include_zero else set()) for tile in tiles}
    for bank in banks:
        for pair in range(bank["graphic_pairs"]):
            written = loaded_tiles(bank, pair) & tiles
            if not written:
                continue
            buffer = bytearray(0x800)
            copy_pair(rom, bank, pair, buffer)
            for tile in written:
                variants[tile].add(bytes(buffer[tile * 32:tile * 32 + 32]))
    return variants


def count_envelope(variants: dict[int, set[bytes]]) -> dict[str, int]:
    counts = [len(contents) for contents in variants.values()]
    if any(len(content) != 32 for contents in variants.values()
           for content in contents):
        raise ValueError("OBJ tile variant is not 32 bytes")
    return {"retained_tiles": len(counts),
            "minimum_variants_per_tile": min(counts, default=0),
            "maximum_variants_per_tile": max(counts, default=0),
            "tile_content_variants_total": sum(counts),
            "zero_content_tiles": sum(bytes(32) in contents
                                      for contents in variants.values())}


def audit_captured_tiles(variants: dict[int, set[bytes]], snapshots,
                         matches_form=None) -> dict[str, int]:
    """Count captured tiles only in frames matching the selected actor form."""
    frames = matched = checked = outside = 0
    for snapshot in snapshots:
        frames += 1
        if matches_form is not None and not matches_form(snapshot):
            continue
        if len(snapshot.vram) < 0x10800:
            raise ValueError("capture lacks the first 64 OBJ tiles")
        matched += 1
        for tile, contents in variants.items():
            observed = snapshot.vram[0x10000 + tile * 32:0x10000 + tile * 32 + 32]
            checked += 1
            outside += observed not in contents
    return {"frames": frames, "matched_form_frames": matched,
            "tile_samples": checked,
            "outside_known_copy_envelope": outside}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--graphics-index", type=Path, required=True)
    parser.add_argument("--pose-catalog", type=Path, required=True)
    parser.add_argument("--type", type=int, required=True)
    parser.add_argument("--animation", type=int, required=True)
    parser.add_argument("--frame", type=int, required=True)
    parser.add_argument("--include-all-form-banks", action="store_true")
    parser.add_argument("--capture", type=Path, action="append",
                        help="compare observed OBJ tile bytes without exporting them")
    args = parser.parse_args()
    try:
        rom = args.rom.read_bytes()
        rom_hash = hashlib.sha256(rom).hexdigest()
        graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
        poses = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
        if graphics.get("rom_sha256") != rom_hash or poses.get("rom_sha256") != rom_hash:
            raise ValueError("ROM and private catalogs do not match")
        form = next(item for item in poses["forms"] if item["type"] == args.type)
        animation = next(item for item in form["animations"]
                         if item["number"] == args.animation)
        pose = animation["poses"][args.frame]
        bank_by_offset = {item["bank_offset"]: item for item in graphics["entries"]}
        current_bank = bank_by_offset[form["bank_offset"]]
        inherited = descriptor_tiles(rom, pose["descriptor_offset"]) - loaded_tiles(
            current_bank, pose["graphic_pair"])
        banks = ([bank_by_offset[item["bank_offset"]] for item in poses["forms"]]
                 if args.include_all_form_banks else [current_bank])
        variants = retained_tile_variants(rom, banks, inherited)
        result = {"type": args.type, "animation": args.animation,
                  "frame": args.frame,
                  "bank_scope": "all_form_banks" if args.include_all_form_banks else "current_form",
                  **count_envelope(variants)}
        if args.capture:
            result["capture_checks"] = {
                str(path): audit_captured_tiles(
                    variants, (snapshot for _, snapshot in read_capture(path)),
                    lambda snapshot: len(match_snapshot(
                        rom, current_bank, form, snapshot).placements) == 1)
                for path in args.capture}
    except (IndexError, KeyError, OSError, StopIteration, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
