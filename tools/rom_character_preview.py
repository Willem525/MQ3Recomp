"""Render a local animation pose from indexed ROM graphics and OAM.

Output contains game art and is restricted to an ignored build-* directory.
The palette comes from a user-provided F8 capture; the distributed tool has
no bundled art or palette. This preview uses a neutral actor transform.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

from character_frames import Snapshot, ensure_private_output, read_capture, render_region
from rom_character_graphics import copy_pair, descriptor_tiles, loaded_tiles
from rom_character_poses import parse_descriptor


def signed_byte(value: int) -> int:
    return value - 256 if value >= 128 else value


def pose_history(animation: dict, frame: int,
                 preceding_animation: dict | None = None) -> tuple[int, ...]:
    """Collect ROM copy pairs in order, including an explicit earlier script."""
    poses = animation["poses"]
    if not 0 <= frame < len(poses):
        raise ValueError("frame is outside animation")
    prior = () if preceding_animation is None else tuple(
        pose["graphic_pair"] for pose in preceding_animation["poses"])
    return prior + tuple(pose["graphic_pair"] for pose in poses[:frame])


def make_pose_snapshot(rom: bytes, bank: dict, descriptor: int, graphic_pair: int,
                       palette: bytes, origin_x: int = 120,
                       origin_y: int = 80, mirrored: bool = False,
                       attr0_upper: int = 0, attr2_base: int = 0,
                       preceding_pairs: tuple[int, ...] = (),
                       require_complete: bool = True) -> Snapshot:
    """Make a GBA OBJ state for private preview or captured-state comparison."""
    boundaries = bank["boundaries"]
    if (not 0 <= graphic_pair < bank["graphic_pairs"] or
            len(boundaries) != bank["graphic_pairs"] * 2 + 1):
        raise ValueError("invalid graphics pair")
    if len(palette) != 1024:
        raise ValueError("expected 1024-byte GBA palette RAM")
    vram = bytearray(98304)
    obj_vram = bytearray(0x800)
    written: set[int] = set()
    for pair in (*preceding_pairs, graphic_pair):
        copy_pair(rom, bank, pair, obj_vram)
        written.update(loaded_tiles(bank, pair))
    missing = descriptor_tiles(rom, descriptor) - written
    if missing and require_complete:
        raise ValueError(f"pose needs {len(missing)} OBJ tiles from earlier graphics state")
    vram[0x10000:0x10800] = obj_vram
    oam = bytearray(1024)
    for slot in range(128):
        struct.pack_into("<H", oam, slot * 8, 0x0200)
    slot = 0
    for group in parse_descriptor(rom, descriptor):
        for offset in group.object_offsets:
            relative_x = signed_byte(rom[offset])
            size = 16 if group.alternate_layout else 8
            x = (origin_x - relative_x - size if mirrored else origin_x + relative_x)
            y = origin_y + signed_byte(rom[offset + 1])
            if y < -16 or y > 223:
                continue
            if slot == 128:
                raise ValueError("pose exceeds OAM capacity")
            flags = struct.unpack_from("<H", rom, offset + 2)[0]
            tile = (flags & 0xF) | ((flags & 0x1F0) << 1)
            palette_bank = (flags & 0xE00) << 3
            attr1 = (x & 511) | (0x4000 if group.alternate_layout else 0)
            attr1 |= ((flags & 0xC000) >> 2) ^ (0x1000 if mirrored else 0)
            struct.pack_into("<HHH", oam, slot * 8, (y & 255) | attr0_upper,
                             attr1, (tile | palette_bank) + attr2_base)
            slot += 1
    registers = bytearray(224)
    struct.pack_into("<H", registers, 0, 0)  # Mode 0, 2D OBJ mapping
    return Snapshot(bytes(registers), bytes(oam), palette, bytes(vram))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--pose-catalog", required=True, type=Path)
    parser.add_argument("--type", required=True, type=int)
    parser.add_argument("--animation", required=True, type=int)
    parser.add_argument("--frame", required=True, type=int)
    parser.add_argument("--preceding-animation", type=int,
                        help="explicit earlier animation number supplying retained OBJ tiles")
    parser.add_argument("--palette-capture", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    ensure_private_output(args.output)
    rom = args.rom.read_bytes()
    graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
    catalog = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
    rom_hash = hashlib.sha256(rom).hexdigest()
    if graphics.get("rom_sha256") != rom_hash or catalog.get("rom_sha256") != rom_hash:
        raise SystemExit("ROM hash does not match both private catalogs")
    form = next(form for form in catalog["forms"] if form["type"] == args.type)
    bank = next(bank for bank in graphics["entries"]
                if bank["bank_offset"] == form["bank_offset"])
    animation = form["animations"][args.animation]
    pose = animation["poses"][args.frame]
    preceding_animation = None
    if args.preceding_animation is not None:
        preceding_animation = next(
            (item for item in form["animations"]
             if item["number"] == args.preceding_animation), None)
        if preceding_animation is None:
            raise SystemExit("preceding animation is outside this form")
    preceding_pairs = pose_history(animation, args.frame, preceding_animation)
    palette = next(read_capture(args.palette_capture))[1].palette
    try:
        snapshot = make_pose_snapshot(rom, bank, pose["descriptor_offset"],
                                      pose["graphic_pair"], palette,
                                      preceding_pairs=preceding_pairs)
    except ValueError as error:
        raise SystemExit(str(error)) from error
    image, _, _ = render_region(snapshot, (0, 0, 240, 160))
    bounds = image.getbbox()
    if bounds:
        image = image.crop(bounds)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    image.save(args.output)
    print(f"private preview: {args.output}, {image.width}x{image.height}")


if __name__ == "__main__":
    main()
