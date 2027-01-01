"""Compare local OBJ captures with a private animation catalog.

This checks paired graphics copies and complete OAM attributes of the
character objects, including vertical culling and horizontal mirroring. It
does not compare the full framebuffer, background, or editable regions.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct

from character_frames import Snapshot, read_capture, render_region
from rom_character_graphics import copy_pair
from rom_character_poses import parse_descriptor
from rom_character_preview import make_pose_snapshot


@dataclass(frozen=True)
class PoseMatch:
    graphic_pair: int | None
    descriptors: tuple[int, ...]
    placements: tuple["PosePlacement", ...] = ()


@dataclass(frozen=True)
class PosePlacement:
    descriptor_offset: int
    oam_start: int
    origin_x: int
    origin_y: int
    mirrored: bool
    attr0_upper: int
    attr2_base: int
    object_count: int


def signed_byte(value: int) -> int:
    return value - 256 if value >= 128 else value


def descriptor_records(rom: bytes, descriptor: int) -> list[tuple[int, int, int, int]]:
    records = []
    for group in parse_descriptor(rom, descriptor):
        for offset in group.object_offsets:
            horizontal = signed_byte(rom[offset])
            vertical = signed_byte(rom[offset + 1])
            flags = struct.unpack_from("<H", rom, offset + 2)[0]
            size = 16 if group.alternate_layout else 8
            records.append((horizontal, vertical, flags, size))
    return records


def tile_number(flags: int) -> int:
    return ((flags & 0xF) | ((flags & 0x1F0) << 1)) & 1023


def source_attr2(flags: int) -> int:
    return tile_number(flags) | ((flags & 0xE00) << 3)


def exact_placement(records: list[tuple[int, int, int, int]],
                    actual: list[tuple[int, int, int]], base_y: int,
                    start: int, descriptor: int) -> PosePlacement | None:
    kept = [(rx, ry, flags, size) for rx, ry, flags, size in records
            if -16 <= ry + base_y <= 223]
    observed = actual[start:start + len(kept)]
    if not kept or len(observed) != len(kept):
        return None
    upper = observed[0][0] & 0xFF00
    attr2_base = (observed[0][2] - source_attr2(kept[0][2])) & 0xFFFF
    for mirrored in (False, True):
        first_x = observed[0][1] & 511
        first_rx, _, _, first_size = kept[0]
        origin_x = ((first_x + first_rx + first_size) if mirrored
                    else (first_x - first_rx)) & 511
        good = True
        for (rx, ry, flags, size), (attr0, attr1, attr2) in zip(kept, observed):
            x = (origin_x - rx - size if mirrored else origin_x + rx) & 511
            expected_attr1 = (x | (0x4000 if size == 16 else 0) |
                              (((flags & 0xC000) >> 2) ^
                               (0x1000 if mirrored else 0)))
            if (attr0 != (upper | ((ry + base_y) & 255)) or
                    attr1 != expected_attr1 or
                    attr2 != ((source_attr2(flags) + attr2_base) & 0xFFFF)):
                good = False
                break
        if good:
            return PosePlacement(descriptor, start, origin_x, base_y,
                                 mirrored, upper, attr2_base, len(kept))
    return None


def match_snapshot(rom: bytes, bank: dict, form: dict, snapshot: Snapshot) -> PoseMatch:
    """Find one graphics pair and any matching descriptor in captured OAM."""
    begin = bank["bank_offset"] + 4
    boundaries = bank["boundaries"]
    if len(boundaries) != 2 * bank["graphic_pairs"] + 1:
        raise ValueError("invalid graphics index")
    pairs = []
    for pair in range(bank["graphic_pairs"]):
        first, middle, end = boundaries[2 * pair:2 * pair + 3]
        if (rom[begin + first:begin + middle] ==
                snapshot.vram[0x10000:0x10000 + middle - first] and
                rom[begin + middle:begin + end] ==
                snapshot.vram[0x10400:0x10400 + end - middle]):
            pairs.append(pair)
    if len(pairs) != 1:
        return PoseMatch(None, ())
    pair = pairs[0]
    candidates = {pose["descriptor_offset"] for animation in form["animations"]
                  for pose in animation["poses"] if pose["graphic_pair"] == pair}
    actual = [struct.unpack_from("<HHH", snapshot.oam, i * 8)
              for i in range(128)]
    placements = []
    for descriptor in candidates:
        records = descriptor_records(rom, descriptor)
        base_y_candidates = set()
        for _, vertical, flags, _ in records:
            for attr0, _, attr2 in actual:
                if tile_number(flags) == (attr2 & 1023):
                    residue = ((attr0 & 255) - vertical) & 255
                    base_y_candidates.update((residue - 256, residue, residue + 256))
        for base_y in base_y_candidates:
            expected = [((vertical + base_y) & 255, tile_number(flags))
                        for _, vertical, flags, _ in records
                        if -16 <= vertical + base_y <= 223]
            if not expected:
                continue
            for start in range(129 - len(expected)):
                if [(attr0 & 255, attr2 & 1023) for attr0, _, attr2 in
                        actual[start:start + len(expected)]] != expected:
                    continue
                placement = exact_placement(records, actual, base_y, start, descriptor)
                if placement:
                    placements.append(placement)
                    break
            if placements and placements[-1].descriptor_offset == descriptor:
                break
    placements.sort(key=lambda item: item.descriptor_offset)
    return PoseMatch(pair, tuple(item.descriptor_offset for item in placements),
                     tuple(placements))


def compare_obj_pixels(rom: bytes, bank: dict, snapshot: Snapshot,
                       pair: int, placement: PosePlacement,
                       obj_vram: bytes | None = None) -> tuple[int, int]:
    """Compare isolated character OBJ pixels, excluding BG composition."""
    reconstructed = make_pose_snapshot(
        rom, bank, placement.descriptor_offset, pair, snapshot.palette,
        placement.origin_x, placement.origin_y, placement.mirrored,
        placement.attr0_upper, placement.attr2_base, require_complete=False)
    if obj_vram is not None:
        if len(obj_vram) != 0x800:
            raise ValueError("stateful OBJ VRAM must contain 2048 bytes")
        graphics = bytearray(reconstructed.vram)
        graphics[0x10000:0x10800] = obj_vram
        reconstructed = Snapshot(reconstructed.registers, reconstructed.oam,
                                 reconstructed.palette, bytes(graphics))
    region = (0, 0, 240, 160)
    selected = set(range(placement.oam_start,
                         placement.oam_start + placement.object_count))
    observed, _, _ = render_region(snapshot, region, selected)
    predicted, _, _ = render_region(reconstructed, region)
    observed_bytes, predicted_bytes = observed.tobytes(), predicted.tobytes()
    mismatched = sum(observed_bytes[i:i + 4] != predicted_bytes[i:i + 4]
                     for i in range(0, len(observed_bytes), 4))
    visible = sum(observed_bytes[i + 3] != 0
                  for i in range(0, len(observed_bytes), 4))
    return mismatched, visible


def verify_capture(rom: bytes, bank: dict, form: dict, capture: Path,
                   verify_obj_pixels: bool = False,
                   verify_stateful_vram: bool = False) -> dict[str, int]:
    counts = defaultdict(int)
    obj_vram: bytearray | None = None
    for _, snapshot in read_capture(capture):
        matched = match_snapshot(rom, bank, form, snapshot)
        if verify_stateful_vram and matched.graphic_pair is not None:
            if obj_vram is None:
                obj_vram = bytearray(snapshot.vram[0x10000:0x10800])
                counts["vram_seed_frames"] += 1
            else:
                copy_pair(rom, bank, matched.graphic_pair, obj_vram)
                observed_vram = snapshot.vram[0x10000:0x10800]
                counts["vram_bytes_checked"] += 0x800
                mismatched_bytes = sum(a != b for a, b in zip(obj_vram, observed_vram))
                counts["vram_bytes_different"] += mismatched_bytes
                if mismatched_bytes:
                    counts["vram_frames_different"] += 1
        if matched.graphic_pair is None:
            counts["graphics_mismatch_or_ambiguous"] += 1
        elif len(matched.descriptors) == 0:
            counts["layout_mismatch"] += 1
        elif len(matched.descriptors) > 1:
            counts["layout_ambiguous"] += 1
        else:
            counts["exact_oam_attributes"] += 1
            if verify_obj_pixels:
                mismatched, visible = compare_obj_pixels(
                    rom, bank, snapshot, matched.graphic_pair,
                    matched.placements[0], bytes(obj_vram) if verify_stateful_vram else None)
                counts["obj_pixels_checked"] += visible
                counts["obj_pixels_different"] += mismatched
                if mismatched:
                    counts["obj_frames_different"] += 1
        counts["total"] += 1
    return dict(counts)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--graphics-index", type=Path, required=True)
    parser.add_argument("--pose-catalog", type=Path, required=True)
    parser.add_argument("--capture", nargs=2, action="append", required=True,
                        metavar=("TYPE", "BIN"))
    parser.add_argument("--verify-obj-pixels", action="store_true",
                        help="compare isolated character pixels after reconstructing VRAM and OAM")
    parser.add_argument("--verify-stateful-vram", action="store_true",
                        help="seed the first captured OBJ VRAM frame, then replay ROM copies")
    args = parser.parse_args()
    rom = args.rom.read_bytes()
    graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
    poses = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
    rom_hash = hashlib.sha256(rom).hexdigest()
    if graphics.get("rom_sha256") != rom_hash or poses.get("rom_sha256") != rom_hash:
        raise SystemExit("ROM hash does not match both private catalogs")
    forms = {form["type"]: form for form in poses["forms"]}
    banks = {bank["bank_offset"]: bank for bank in graphics["entries"]}
    failed = False
    for type_number, capture_name in args.capture:
        form = forms[int(type_number)]
        bank = banks[form["bank_offset"]]
        counts = verify_capture(rom, bank, form, Path(capture_name),
                                args.verify_obj_pixels or args.verify_stateful_vram,
                                args.verify_stateful_vram)
        print(f"type {type_number}, {Path(capture_name).name}: {counts}")
        failed |= counts.get("exact_oam_attributes", 0) != counts["total"]
        if args.verify_obj_pixels or args.verify_stateful_vram:
            failed |= counts.get("obj_pixels_different", 0) != 0
        if args.verify_stateful_vram:
            failed |= counts.get("vram_bytes_different", 0) != 0
    if failed:
        raise SystemExit("capture mismatch or ambiguous layout")


if __name__ == "__main__":
    main()
