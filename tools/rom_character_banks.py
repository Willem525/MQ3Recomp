"""Locate length-prefixed graphics banks using private OBJ captures and a local ROM.

This tool reports addresses and sizes only. It never exports game graphics.
Keep its input captures and any reports outside Git.
"""

from __future__ import annotations

import argparse
from collections import Counter
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct

from character_frames import ensure_private_output, read_capture


ROM_BASE = 0x08000000
MAX_BANK_BYTES = 0x40000


@dataclass(frozen=True)
class Bank:
    offset: int
    size: int
    hits: int
    references: int


@dataclass(frozen=True)
class FrameIndex:
    offset: int
    boundaries: tuple[int, ...]

    @property
    def frames(self) -> int:
        return len(self.boundaries) - 1

    @property
    def empty_frames(self) -> int:
        return sum(a == b for a, b in zip(self.boundaries, self.boundaries[1:]))

    @property
    def graphic_pairs(self) -> int:
        if self.frames % 2:
            raise ValueError("graphics blocks cannot be paired")
        return self.frames // 2


@dataclass(frozen=True)
class PairVerification:
    total: int
    exact: int
    issues: tuple[tuple[int, str], ...]
    ambiguous_frames: tuple[int, ...]


def referenced_rom_offsets(rom: bytes) -> Counter[int]:
    """Collect aligned ROM pointers without assuming a game-specific table address."""
    references: Counter[int] = Counter()
    for position in range(0, len(rom) - 3, 4):
        address = struct.unpack_from("<I", rom, position)[0]
        offset = address - ROM_BASE
        if 0 <= offset < len(rom) - 4 and offset % 4 == 0:
            references[offset] += 1
    return references


def matching_runs(rom: bytes, captures: list[Path], maximum: int = 8) -> set[int]:
    """Find unambiguous 4-tile runs from sampled OBJ VRAM frames in the ROM."""
    hits: set[int] = set()
    for capture in captures:
        frames = list(read_capture(capture))
        if not frames:
            continue
        for _, snapshot in (frames[0], frames[len(frames) // 2], frames[-1]):
            graphics = snapshot.vram[0x10000:0x10800]
            for tile in range(0, 64, 4):
                run = graphics[tile * 32:(tile + 4) * 32]
                if len(set(run)) < 8:
                    continue
                locations = []
                start = 0
                while len(locations) <= maximum:
                    position = rom.find(run, start)
                    if position < 0:
                        break
                    locations.append(position)
                    start = position + 1
                if len(locations) <= maximum:
                    hits.update(locations)
    return hits


def candidate_banks(rom: bytes, references: Counter[int], hits: set[int]) -> list[Bank]:
    banks = []
    for offset, count in references.items():
        size = struct.unpack_from("<I", rom, offset)[0]
        end = offset + 4 + size
        if size < 128 or size > MAX_BANK_BYTES or size % 32 or end > len(rom):
            continue
        score = sum(offset + 4 <= hit and hit + 128 <= end for hit in hits)
        if score >= 3:
            banks.append(Bank(offset, size, score, count))
    return sorted(banks, key=lambda bank: (-bank.hits, -bank.references, bank.size, bank.offset))


def pointer_tables(rom: bytes, banks: set[int], width: int = 8) -> list[tuple[int, int]]:
    """Report candidate tables that reference all independently located banks."""
    if not banks:
        return []
    pointers = [struct.unpack_from("<I", rom, position)[0] - ROM_BASE
                for position in range(0, len(rom) - 3, 4)]
    found = []
    for index in range(len(pointers) - width + 1):
        window = pointers[index:index + width]
        matches = set(window) & banks
        if matches == banks and all(0 <= offset < len(rom) - 4 and
                                    128 <= (size := struct.unpack_from("<I", rom, offset)[0]) <= MAX_BANK_BYTES and
                                    size % 32 == 0 and offset + 4 + size <= len(rom)
                                    for offset in window):
            found.append((index * 4, len(matches)))
    return found


def frame_indices(rom: bytes, bank_size: int, observed: set[int] | None = None,
                  minimum_frames: int = 8, maximum_block_bytes: int = 0x1000) -> list[FrameIndex]:
    """Find monotone 16-bit frame boundaries ending at a bank's byte size.

    A zero-length entry is allowed: two adjacent boundaries may be equal.
    This discovers graphics blocks; animation scripts and OAM are separate.
    """
    if bank_size <= 0 or bank_size > 0xFFFF or bank_size % 32:
        return []
    marker = struct.pack("<HH", bank_size, 0)
    found: list[FrameIndex] = []
    position = 0
    while (position := rom.find(marker, position)) >= 0:
        cursor = position
        reversed_boundaries = [bank_size]
        while cursor >= 2:
            previous = struct.unpack_from("<H", rom, cursor - 2)[0]
            if (previous % 32 or previous > reversed_boundaries[-1] or
                    reversed_boundaries[-1] - previous > maximum_block_bytes):
                break
            reversed_boundaries.append(previous)
            cursor -= 2
            if previous == 0:
                break
        boundaries = tuple(reversed(reversed_boundaries))
        if (boundaries[0] == 0 and len(boundaries) > minimum_frames and
                (observed is None or observed.issubset(boundaries))):
            found.append(FrameIndex(cursor, boundaries))
        position += 1
    return sorted(found, key=lambda item: (-item.frames, item.offset))


def observed_frame_starts(rom: bytes, bank: Bank, captures: list[Path]) -> set[int]:
    """Return unique tile runs at OBJ VRAM's start that occur in one bank."""
    starts: set[int] = set()
    begin = bank.offset + 4
    end = begin + bank.size
    for capture in captures:
        for _, snapshot in read_capture(capture):
            run = snapshot.vram[0x10000:0x10080]
            first = rom.find(run, begin, end)
            if first >= 0 and rom.find(run, first + 1, end) < 0:
                starts.add(first - begin)
    return starts


def verify_paired_capture(rom: bytes, bank: Bank, index: FrameIndex, capture: Path,
                          first_vram: int = 0x10000, second_vram: int = 0x10400) -> PairVerification:
    """Compare two source blocks with their distinct OBJ VRAM destinations.

    This proves captured graphics copies only; OAM, timing and animation
    reachability require separate checks.
    """
    if index.frames % 2:
        raise ValueError("graphics index has an odd block count")
    boundaries = index.boundaries
    boundary_map = {offset: number for number, offset in enumerate(boundaries[:-1])
                    if number % 2 == 0}
    begin = bank.offset + 4
    end = begin + bank.size
    total = exact = 0
    issues = []
    ambiguous = []
    for number, snapshot in read_capture(capture):
        total += 1
        vram = snapshot.vram
        run = vram[first_vram:first_vram + 128]
        if len(run) != 128:
            issues.append((number, "truncated VRAM"))
            continue
        location = begin
        found = 0
        candidate = 0
        first_match = 0
        second_match = 0
        while (location := rom.find(run, location, end)) >= 0:
            found += 1
            block = boundary_map.get(location - begin)
            if block is not None:
                candidate += 1
                first = rom[begin + boundaries[block]:begin + boundaries[block + 1]]
                second = rom[begin + boundaries[block + 1]:begin + boundaries[block + 2]]
                if vram[first_vram:first_vram + len(first)] == first:
                    first_match += 1
                    if vram[second_vram:second_vram + len(second)] == second:
                        second_match += 1
            location += 1
        if second_match:
            exact += 1
            if second_match > 1:
                ambiguous.append(number)
        elif not found:
            issues.append((number, "source not found"))
        elif not candidate:
            issues.append((number, "source is not a paired pose start"))
        elif not first_match:
            issues.append((number, "first OBJ block differs"))
        else:
            issues.append((number, "second OBJ block differs"))
    return PairVerification(total, exact, tuple(issues), tuple(ambiguous))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--capture", nargs=2, action="append", required=True,
                        metavar=("LABEL", "BIN"))
    parser.add_argument("--catalog", type=Path,
                        help="write a ROM-specific index into a private ignored build-* directory")
    parser.add_argument("--verify-pairs", action="store_true",
                        help="require both OBJ graphics blocks to match every captured frame")
    args = parser.parse_args()
    rom = args.rom.read_bytes()
    references = referenced_rom_offsets(rom)
    grouped: dict[str, list[Path]] = {}
    for label, path in args.capture:
        grouped.setdefault(label, []).append(Path(path))
    selected: dict[int, str] = {}
    capture_banks: dict[int, list[Path]] = {}
    for label, captures in grouped.items():
        hits = matching_runs(rom, captures)
        banks = candidate_banks(rom, references, hits)
        if not banks:
            raise SystemExit(f"{label}: no graphics bank matched")
        best = banks[0]
        if len(banks) > 1 and banks[1].hits == best.hits:
            raise SystemExit(f"{label}: graphics bank is ambiguous")
        selected[best.offset] = label
        capture_banks[best.offset] = captures
        print(f"{label}: bank 0x{best.offset:06x}, size {best.size}, "
              f"matched runs {best.hits}, pointer references {best.references}")
    tables = pointer_tables(rom, set(selected))
    print("shared pointer tables:", ", ".join(f"0x{offset:06x}" for offset, _ in tables[:12]) or "none")
    if tables:
        table = tables[0][0]
        entries = []
        for index in range(8):
            offset = struct.unpack_from("<I", rom, table + index * 4)[0] - ROM_BASE
            size = struct.unpack_from("<I", rom, offset)[0]
            observed = (observed_frame_starts(rom, Bank(offset, size, 0, 0), capture_banks[offset])
                        if offset in capture_banks else None)
            indices = frame_indices(rom, size, observed)
            summary = (f"{indices[0].graphic_pairs} graphic pairs "
                       f"({indices[0].frames} blocks, {indices[0].empty_frames} empty)"
                       if len(indices) == 1 else f"{len(indices)} frame-index candidates")
            print(f"  entry {index}: 0x{offset:06x}, size {size}, "
                  f"{selected.get(offset, 'unassigned')}, {summary}")
            if args.verify_pairs and offset in capture_banks:
                if len(indices) != 1:
                    raise SystemExit("cannot verify ambiguous graphics index")
                for capture in capture_banks[offset]:
                    result = verify_paired_capture(rom, Bank(offset, size, 0, 0), indices[0], capture)
                    print(f"    paired OBJ copies: {result.exact}/{result.total} exact, "
                          f"{len(result.ambiguous_frames)} source-ambiguous, "
                          f"{capture.name}")
                    if result.exact != result.total:
                        raise SystemExit(f"{capture}: pair mismatch at {result.issues[:5]}")
            entries.append({"index": index, "label": selected.get(offset),
                            "bank_offset": offset, "bank_size": size,
                            "frame_index_offset": indices[0].offset if len(indices) == 1 else None,
                            "graphic_pairs": indices[0].graphic_pairs if len(indices) == 1 else None,
                            "boundaries": list(indices[0].boundaries) if len(indices) == 1 else None,
                            "observed_starts": sorted(observed) if observed is not None else []})
        if args.catalog:
            ensure_private_output(args.catalog)
            if any(entry["boundaries"] is None for entry in entries):
                raise SystemExit("catalog not written: some frame indices are ambiguous")
            args.catalog.parent.mkdir(parents=True, exist_ok=True)
            args.catalog.write_text(json.dumps({"format": 1,
                                                "rom_sha256": hashlib.sha256(rom).hexdigest(),
                                                "entries": entries}, indent=2) + "\n",
                                    encoding="utf-8")
            print(f"private catalog: {args.catalog}")
    elif args.catalog:
        raise SystemExit("catalog not written: no shared bank pointer table")


if __name__ == "__main__":
    main()
