"""Analyze OBJ tiles retained between ROM animation frames.

Each graphics pair overwrites only the copied tile ranges. Other OBJ tiles
keep their previous VRAM contents, so a pose may depend on earlier frames.
This tool reads local catalogs and prints counts only; it exports no art.
"""

from __future__ import annotations

import argparse
from collections import Counter, deque
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct

from rom_character_poses import parse_descriptor


def loaded_tiles(bank: dict, pair: int) -> set[int]:
    boundaries = bank["boundaries"]
    if not 0 <= pair < bank["graphic_pairs"]:
        raise ValueError("graphics pair is outside bank")
    first, middle, end = boundaries[2 * pair:2 * pair + 3]
    if any(offset % 32 for offset in (first, middle, end)) or first > middle or middle > end:
        raise ValueError("invalid graphics pair boundaries")
    return set(range((middle - first) // 32)) | set(
        range(32, 32 + (end - middle) // 32))


def copy_pair(rom: bytes, bank: dict, pair: int, obj_vram: bytearray) -> None:
    """Apply the two partial ROM copies while retaining all other OBJ bytes."""
    if len(obj_vram) < 0x800:
        raise ValueError("OBJ VRAM slice must contain both copy areas")
    loaded_tiles(bank, pair)  # Validate pair index and tile alignment.
    first, middle, end = bank["boundaries"][2 * pair:2 * pair + 3]
    begin = bank["bank_offset"] + 4
    first_size, second_size = middle - first, end - middle
    if (begin < 0 or begin + end > len(rom) or
            first_size > 0x400 or second_size > 0x400):
        raise ValueError("graphics source exceeds OBJ copy area")
    obj_vram[:first_size] = rom[begin + first:begin + middle]
    obj_vram[0x400:0x400 + second_size] = rom[begin + middle:begin + end]


def descriptor_tiles(rom: bytes, descriptor: int) -> set[int]:
    """Enumerate 4bpp 2D OBJ tiles read by each 8x8 or 16x16 object."""
    tiles = set()
    for group in parse_descriptor(rom, descriptor):
        for offset in group.object_offsets:
            flags = struct.unpack_from("<H", rom, offset + 2)[0]
            tile = ((flags & 15) | ((flags & 0x1F0) << 1)) & 1023
            tiles.add(tile)
            if group.alternate_layout:
                tiles.update((tile + 1, tile + 32, tile + 33))
    return tiles


def animation_dependencies(rom: bytes, bank: dict, animation: dict) -> list[dict]:
    initialized: set[int] = set()
    report = []
    for frame, pose in enumerate(animation["poses"]):
        pair = pose["graphic_pair"]
        current = loaded_tiles(bank, pair)
        initialized.update(current)
        required = descriptor_tiles(rom, pose["descriptor_offset"])
        report.append({"frame": frame, "pair": pair,
                       "carried_from_prior_frame": sorted(required - current),
                       "requires_prior_animation": sorted(required - initialized)})
    return report


def preceding_animation_variants(rom: bytes, bank: dict, form: dict,
                                 animation: dict) -> dict[str, int]:
    """Count possible entry tile states, without assuming transition reachability."""
    missing = sorted({tile for dependency in animation_dependencies(rom, bank, animation)
                      for tile in dependency["requires_prior_animation"]})
    if not missing:
        return {"required_tiles": 0, "complete_predecessors": 0,
                "incomplete_predecessors": 0, "distinct_complete_states": 0}
    signatures = set()
    complete = 0
    incomplete = 0
    for predecessor in form["animations"]:
        state = bytearray(0x800)
        written: set[int] = set()
        for pose in predecessor["poses"]:
            pair = pose["graphic_pair"]
            copy_pair(rom, bank, pair, state)
            written.update(loaded_tiles(bank, pair))
        if not set(missing).issubset(written):
            incomplete += 1
            continue
        complete += 1
        source = b"".join(state[(tile // 32) * 0x400 + (tile % 32) * 32:
                                 (tile // 32) * 0x400 + (tile % 32) * 32 + 32]
                          for tile in missing)
        signatures.add(hashlib.sha256(source).digest())
    return {"required_tiles": len(missing), "complete_predecessors": complete,
            "incomplete_predecessors": incomplete,
            "distinct_complete_states": len(signatures)}


def preceding_frame_state_groups(rom: bytes, bank: dict, form: dict,
                                 animation: dict, frame: int) -> dict:
    """Group complete single-script predecessors by retained tile contents.

    This is an overapproximation of possible immediate transitions. Incomplete
    predecessors may become complete after a longer history and remain listed
    separately; this function never treats their zero-filled tiles as data.
    """
    dependencies = animation_dependencies(rom, bank, animation)
    if not 0 <= frame < len(dependencies):
        raise ValueError("frame is outside animation")
    missing = dependencies[frame]["requires_prior_animation"]
    if any(not 0 <= tile < 64 for tile in missing):
        raise ValueError("retained OBJ tile is outside the two copy areas")
    signatures: dict[bytes, list[int]] = {}
    incomplete = []
    for predecessor in form["animations"]:
        obj_vram = bytearray(0x800)
        written = set()
        for pose in predecessor["poses"]:
            pair = pose["graphic_pair"]
            copy_pair(rom, bank, pair, obj_vram)
            written.update(loaded_tiles(bank, pair))
        if not set(missing).issubset(written):
            incomplete.append(predecessor["number"])
            continue
        state = b"".join(obj_vram[(tile // 32) * 0x400 + (tile % 32) * 32:
                                  (tile // 32) * 0x400 + (tile % 32) * 32 + 32]
                         for tile in missing)
        signatures.setdefault(state, []).append(predecessor["number"])
    groups = [{"state_sha256": hashlib.sha256(state).hexdigest(),
               "predecessors": numbers} for state, numbers in signatures.items()]
    groups.sort(key=lambda group: group["predecessors"][0])
    return {"required_tiles": missing,
            "complete_groups": groups,
            "incomplete_predecessors": incomplete}


@dataclass
class RetainedStateSpace:
    states: set[tuple[bytes | None, ...]]
    truncated: bool

    @property
    def complete(self) -> set[tuple[bytes, ...]]:
        return {state for state in self.states if None not in state}


def retained_state_space(rom: bytes, bank: dict, form: dict,
                         required_tiles: list[int],
                         max_states: int = 10000) -> RetainedStateSpace:
    """Enumerate tile states after any sequence of catalogued animations.

    The initial state has unknown tiles. Each script makes a partial assignment
    to the required slots; the search reaches a fixed point or reports its cap.
    This overapproximates transitions and assumes these scripts are the only
    writers of those slots. It does not prove actual gameplay reachability.
    """
    if (not required_tiles or len(set(required_tiles)) != len(required_tiles) or
            any(type(tile) is not int or not 0 <= tile < 64
                for tile in required_tiles) or max_states < 1):
        raise ValueError("invalid retained-tile state space")
    writes = []
    for animation in form["animations"]:
        obj_vram = bytearray(0x800)
        loaded = set()
        for pose in animation["poses"]:
            pair = pose["graphic_pair"]
            copy_pair(rom, bank, pair, obj_vram)
            loaded.update(loaded_tiles(bank, pair))
        writes.append(tuple(
            bytes(obj_vram[(tile // 32) * 0x400 + (tile % 32) * 32:
                           (tile // 32) * 0x400 + (tile % 32) * 32 + 32])
            if tile in loaded else None for tile in required_tiles))
    initial = tuple(None for _ in required_tiles)
    states = {initial}
    pending = deque((initial,))
    while pending:
        state = pending.popleft()
        for write in writes:
            next_state = tuple(value if value is not None else old
                               for old, value in zip(state, write))
            if next_state in states:
                continue
            if len(states) >= max_states:
                return RetainedStateSpace(states, True)
            states.add(next_state)
            pending.append(next_state)
    return RetainedStateSpace(states, False)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--pose-catalog", required=True, type=Path)
    args = parser.parse_args()
    rom = args.rom.read_bytes()
    graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
    catalog = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
    rom_hash = hashlib.sha256(rom).hexdigest()
    if graphics.get("rom_sha256") != rom_hash or catalog.get("rom_sha256") != rom_hash:
        raise SystemExit("ROM hash does not match both private catalogs")
    banks = {bank["bank_offset"]: bank for bank in graphics["entries"]}
    for form in catalog["forms"]:
        bank = banks[form["bank_offset"]]
        stats = Counter()
        for animation in form["animations"]:
            for dependency in animation_dependencies(rom, bank, animation):
                stats["poses"] += 1
                stats["carried_within_or_before_script"] += bool(
                    dependency["carried_from_prior_frame"])
                stats["needs_prior_script"] += bool(
                    dependency["requires_prior_animation"])
        print(f"type {form['type']} {form['label'] or 'unassigned'}: {dict(stats)}")
        for animation in form["animations"]:
            variants = preceding_animation_variants(rom, bank, form, animation)
            if variants["required_tiles"]:
                print(f"  animation {animation['number']} entry state: {variants}")


if __name__ == "__main__":
    main()
