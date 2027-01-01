"""Index animation references in a local ROM without exporting graphics.

The table offsets come from local inspection of the user's ROM and are command
line inputs. A graphics index from rom_character_banks.py is also required.
All ROM-specific output must remain in an ignored build-* directory.
"""

from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass
import hashlib
import json
from pathlib import Path
import struct

from character_frames import ensure_private_output


ROM_BASE = 0x08000000
MAX_ANIMATIONS = 256
MAX_POSES = 256


@dataclass(frozen=True)
class PoseReference:
    offset: int
    duration: int
    descriptor_offset: int
    graphics_index_offset: int
    graphic_pair: int


@dataclass(frozen=True)
class Animation:
    number: int
    script_offset: int
    poses: tuple[PoseReference, ...]
    end_command: int


@dataclass(frozen=True)
class DescriptorGroup:
    header_offset: int
    alternate_layout: bool
    object_offsets: tuple[int, ...]


def rom_pointer(rom: bytes, offset: int) -> int:
    if offset < 0 or offset + 4 > len(rom):
        raise ValueError("pointer is outside ROM")
    value = struct.unpack_from("<I", rom, offset)[0]
    if not ROM_BASE <= value < ROM_BASE + len(rom):
        raise ValueError("not a ROM pointer")
    return value - ROM_BASE


def boundary_addresses(entry: dict) -> dict[int, int]:
    boundaries = entry["boundaries"]
    if (not isinstance(boundaries, list) or len(boundaries) < 3 or
            (len(boundaries) - 1) % 2 or boundaries[0] != 0 or
            any(a > b for a, b in zip(boundaries, boundaries[1:]))):
        raise ValueError("invalid graphics boundaries")
    start = entry["frame_index_offset"]
    return {start + 2 * block: block // 2
            for block in range(0, len(boundaries) - 1, 2)}


def parse_descriptor(rom: bytes, offset: int) -> tuple[DescriptorGroup, ...]:
    """Walk the counted OAM groups and record offsets, not sprite bytes."""
    if not 0 <= offset < len(rom):
        raise ValueError("descriptor is outside ROM")
    group_count = rom[offset]
    if not 1 <= group_count <= 32:
        raise ValueError("invalid OAM group count")
    cursor = offset + 1
    groups = []
    total_objects = 0
    for _ in range(group_count):
        if cursor >= len(rom):
            raise ValueError("truncated OAM group")
        header_offset = cursor
        header = rom[cursor]
        object_count = header & 0x7F
        if object_count == 0 or total_objects + object_count > 128:
            raise ValueError("invalid OAM object count")
        cursor += 1
        if cursor + 4 * object_count > len(rom):
            raise ValueError("truncated OAM objects")
        groups.append(DescriptorGroup(header_offset, bool(header & 0x80),
                                      tuple(cursor + 4 * i for i in range(object_count))))
        cursor += 4 * object_count
        total_objects += object_count
    return tuple(groups)


def parse_animation(rom: bytes, script_offset: int, descriptor_base: int,
                    pairs: dict[int, int], number: int = 0) -> Animation:
    """Parse the frame records selected by the ROM's animation interpreter.

    A normal record is one duration byte and two 32-bit offsets relative to
    descriptor_base. Control bytes 0xfb..0xfe end the linear frame list;
    control flow must be checked separately before claiming reachability.
    """
    cursor = script_offset
    poses = []
    for _ in range(MAX_POSES):
        if not 0 <= cursor < len(rom):
            raise ValueError("animation runs outside ROM")
        duration = rom[cursor]
        if 0xFB <= duration <= 0xFE:
            return Animation(number, script_offset, tuple(poses), duration)
        if cursor + 9 > len(rom):
            raise ValueError("truncated animation frame")
        descriptor = descriptor_base + struct.unpack_from("<I", rom, cursor + 1)[0]
        graphics = descriptor_base + struct.unpack_from("<I", rom, cursor + 5)[0]
        if not 0 <= descriptor < len(rom):
            raise ValueError("descriptor is outside ROM")
        parse_descriptor(rom, descriptor)
        if graphics not in pairs:
            raise ValueError("graphics reference is not a bank pair")
        poses.append(PoseReference(cursor, duration, descriptor, graphics,
                                   pairs[graphics]))
        cursor += 9
    raise ValueError("animation exceeds frame limit")


def scan_animation_table(rom: bytes, table_offset: int, descriptor_base: int,
                         pairs: dict[int, int]) -> tuple[Animation, ...]:
    """Stop at the first entry that is not a script for the selected bank."""
    animations = []
    for number in range(MAX_ANIMATIONS):
        try:
            script = rom_pointer(rom, table_offset + 4 * number)
            animation = parse_animation(rom, script, descriptor_base, pairs, number)
        except ValueError:
            break
        animations.append(animation)
    if not animations:
        raise ValueError("animation table has no valid entries")
    return tuple(animations)


def scan_forms(rom: bytes, graphics_index: dict, animation_master: int,
               bank_master: int, descriptor_base: int, first_entry: int,
               entry_count: int) -> list[dict]:
    if hashlib.sha256(rom).hexdigest() != graphics_index.get("rom_sha256"):
        raise ValueError("graphics index belongs to a different ROM")
    banks = {entry["bank_offset"]: entry for entry in graphics_index["entries"]}
    forms = []
    for type_number in range(first_entry, first_entry + entry_count):
        bank_offset = rom_pointer(rom, bank_master + 4 * type_number)
        if bank_offset not in banks:
            raise ValueError(f"type {type_number}: graphics bank is not indexed")
        entry = banks[bank_offset]
        pairs = boundary_addresses(entry)
        table = rom_pointer(rom, animation_master + 4 * type_number)
        animations = scan_animation_table(rom, table, descriptor_base, pairs)
        descriptor_offsets = {pose.descriptor_offset for animation in animations
                              for pose in animation.poses}
        descriptors = [{"offset": offset,
                        "groups": [asdict(group) for group in parse_descriptor(rom, offset)]}
                       for offset in sorted(descriptor_offsets)]
        used = {pose.graphic_pair for animation in animations for pose in animation.poses}
        boundaries = entry["boundaries"]
        missing = [pair for pair in range(len(pairs)) if pair not in used]
        missing_nonempty = [pair for pair in missing if
                            boundaries[2 * pair] != boundaries[2 * pair + 2]]
        forms.append({"type": type_number, "label": entry.get("label"),
                      "bank_offset": bank_offset, "animation_table_offset": table,
                      "graphic_pairs": len(pairs), "used_pairs": len(used),
                      "unreferenced_pairs": missing,
                      "unreferenced_nonempty_pairs": missing_nonempty,
                      "descriptors": descriptors,
                      "animations": [{**asdict(animation),
                                      "poses": [asdict(pose) for pose in animation.poses]}
                                     for animation in animations]})
    return forms


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--animation-master-offset", required=True, type=lambda s: int(s, 0))
    parser.add_argument("--bank-master-offset", required=True, type=lambda s: int(s, 0))
    parser.add_argument("--descriptor-base-offset", required=True, type=lambda s: int(s, 0))
    parser.add_argument("--first-entry", required=True, type=int)
    parser.add_argument("--entry-count", required=True, type=int)
    parser.add_argument("--catalog", required=True, type=Path)
    args = parser.parse_args()
    ensure_private_output(args.catalog)
    rom = args.rom.read_bytes()
    index = json.loads(args.graphics_index.read_text(encoding="utf-8"))
    forms = scan_forms(rom, index, args.animation_master_offset,
                       args.bank_master_offset, args.descriptor_base_offset,
                       args.first_entry, args.entry_count)
    for form in forms:
        pose_count = sum(len(animation["poses"]) for animation in form["animations"])
        print(f"type {form['type']} {form['label'] or 'unassigned'}: "
              f"{len(form['animations'])} animations, {pose_count} frame references, "
              f"{len(form['descriptors'])} descriptors, "
              f"{form['used_pairs']}/{form['graphic_pairs']} graphic pairs, "
              f"{len(form['unreferenced_nonempty_pairs'])} nonempty pairs unreferenced")
    args.catalog.parent.mkdir(parents=True, exist_ok=True)
    args.catalog.write_text(json.dumps({"format": 1,
                                        "rom_sha256": hashlib.sha256(rom).hexdigest(),
                                        "forms": forms}, indent=2) + "\n", encoding="utf-8")
    print(f"private animation catalog: {args.catalog}")


if __name__ == "__main__":
    main()
