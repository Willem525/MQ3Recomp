"""Build a private, uniform-color profile from one local OBJ graphics bank.

The selected 4bpp palette indices must be visually reviewed as one semantic
area before use. This tool applies their tile pixels across every graphics
block of one form, including animation variants that retain earlier tiles.
It never embeds ROM graphics or fingerprints in repository files.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from collections import Counter
from pathlib import Path

from character_forms import (FORMS, bank_signatures, classify, gba_color,
                             profile_edits, sector_profile_bytes)
from character_frames import ensure_private_output, read_capture, render_region, tile_hash
from rom_character_diff import match_snapshot


def palette_changes_from_profile(content: bytes, rom_hash: str
                                 ) -> dict[tuple[str, int], int]:
    """Read a legacy palette profile without importing its fingerprints."""
    if content[:8] != b"MQ3MCL01":
        raise ValueError("existing palette profile does not match this ROM")
    return profile_edits(content, rom_hash)[0]


def bank_palette_pixels(rom: bytes, bank: dict,
                        indices: set[int]) -> set[tuple[int, int]]:
    """Return (tile fingerprint, local pixel) for selected raw 4bpp colors."""
    if (not indices or any(type(index) is not int or not 1 <= index <= 15
                           for index in indices)):
        raise ValueError("select raw 4bpp OBJ indices from 1 to 15")
    begin = bank.get("bank_offset")
    size = bank.get("bank_size")
    if (type(begin) is not int or type(size) is not int or size <= 0 or
            size % 32 or begin < 0 or begin + 4 + size > len(rom) or
            int.from_bytes(rom[begin:begin + 4], "little") != size):
        raise ValueError("invalid indexed graphics bank")
    keys = set()
    for offset in range(begin + 4, begin + 4 + size, 32):
        tile = rom[offset:offset + 32]
        fingerprint = tile_hash(tile)
        for byte_offset, value in enumerate(tile):
            if value & 15 in indices:
                keys.add((fingerprint, byte_offset * 2))
            if value >> 4 in indices:
                keys.add((fingerprint, byte_offset * 2 + 1))
    return keys


def audit_visible_pixels(sources: list[tuple[int, int, bool] | None],
                         objects: list[int | None], palette_indices: list[int],
                         actor_slots: set[int], keys: set[tuple[int, int]],
                         raw_indices: set[int]) -> Counter:
    """Check selected source pixels against actor placement in one OBJ image."""
    if len(sources) != len(objects) or len(sources) != len(palette_indices):
        raise ValueError("inconsistent OBJ audit maps")
    result = Counter()
    shifted = {index + 1 for index in raw_indices}
    for source, obj, index in zip(sources, objects, palette_indices):
        if source is None:
            continue
        targeted = (not source[2] and source[:2] in keys and index in shifted)
        in_actor = obj in actor_slots
        if targeted:
            result["targeted_pixels_actor" if in_actor else "targeted_pixels_outside"] += 1
        if in_actor and index in shifted and not targeted:
            result["actor_pixels_uncovered"] += 1
    return result


def audit_capture(rom: bytes, graphics_index: dict, pose_catalog: dict,
                  catalog: dict, form: str, indices: set[int],
                  capture: Path) -> dict[str, int]:
    """Recheck local F8 OBJ pixels against the exact ROM-derived actor OAM."""
    digest = hashlib.sha256(rom).hexdigest()
    if (pose_catalog.get("rom_sha256") != digest or
            graphics_index.get("rom_sha256") != digest or
            catalog.get("rom_sha256") != digest):
        raise ValueError("audit inputs belong to different ROMs")
    bank = next((entry for entry in graphics_index["entries"]
                 if entry.get("label") == "mickey_" + form), None)
    if bank is None:
        raise ValueError("form graphics bank is missing")
    poses = [entry for entry in pose_catalog["forms"]
             if entry.get("bank_offset") == bank["bank_offset"]]
    if len(poses) != 1:
        raise ValueError("form pose catalog is missing or ambiguous")
    keys = bank_palette_pixels(rom, bank, indices)
    counts = Counter()
    for _, snapshot in read_capture(capture):
        counts["capture_frames"] += 1
        identified, _ = classify(snapshot, catalog)
        if identified != form:
            counts["other_form_frames"] += 1
            continue
        counts["form_frames"] += 1
        matched = match_snapshot(rom, bank, poses[0], snapshot)
        if len(matched.placements) != 1:
            counts["unmatched_frames"] += 1
            continue
        counts["matched_frames"] += 1
        placement = matched.placements[0]
        slots = set(range(placement.oam_start,
                          placement.oam_start + placement.object_count))
        sources = [None] * (240 * 160)
        objects = [None] * (240 * 160)
        _, _, palette_indices = render_region(
            snapshot, (0, 0, 240, 160), source_map=sources, object_map=objects)
        counts.update(audit_visible_pixels(sources, objects, palette_indices,
                                           slots, keys, indices))
    return dict(counts)


def uniform_section_catalog(rom: bytes, graphics_index: dict, form: str,
                            name: str, indices: set[int]) -> dict:
    """Describe one audited private section for a future local editor."""
    if (not name or len(name) > 80 or name != name.strip() or
            any(ord(character) < 32 for character in name)):
        raise ValueError("section name must be 1 to 80 printable characters")
    bank = next((entry for entry in graphics_index["entries"]
                 if entry.get("label") == "mickey_" + form), None)
    if bank is None:
        raise ValueError("form graphics bank is missing")
    grouped = {}
    for fingerprint, pixel in bank_palette_pixels(rom, bank, indices):
        grouped[fingerprint] = grouped.get(fingerprint, 0) | (1 << pixel)
    return {
        "format": 1,
        "rom_sha256": hashlib.sha256(rom).hexdigest(),
        "sections": [{
            "form": form,
            "name": name,
            "preview_palette_indices": sorted(indices),
            "rules": [{"tile_hash": f"{fingerprint:016x}",
                       "pixel_mask": f"{mask:016x}"}
                      for fingerprint, mask in sorted(grouped.items())],
        }],
    }


def uniform_bank_profile(rom: bytes, graphics_index: dict, catalog: dict,
                         form: str, indices: set[int], color: int,
                         previous_profile: bytes | None = None
                         ) -> tuple[bytes, dict[str, int]]:
    """Encode local sector rules after checking the ROM and form catalog."""
    digest = hashlib.sha256(rom).hexdigest()
    if (form not in FORMS or type(color) is not int or not 0 <= color <= 0x7FFF or
            graphics_index.get("rom_sha256") != digest or
            catalog.get("rom_sha256") != digest or
            catalog.get("fingerprint_source") != "rom_banks"):
        raise ValueError("profile needs the matching ROM bank catalog")
    signatures = bank_signatures(rom, graphics_index, digest)
    for name in FORMS:
        expected = signatures[name] - set().union(
            *(signatures[other] for other in FORMS if other != name))
        given = catalog.get("forms", {}).get(name, {}).get("unique_tile_hashes")
        if (not isinstance(given, list) or
                given != [f"{value:016x}" for value in sorted(expected)]):
            raise ValueError("form fingerprints do not match graphics banks")
    bank = next((entry for entry in graphics_index["entries"]
                 if entry.get("label") == "mickey_" + form), None)
    if bank is None:
        raise ValueError("form graphics bank is missing")
    keys = bank_palette_pixels(rom, bank, indices)
    if not keys:
        raise ValueError("selected indices have no pixels in this bank")
    edits = {(form, fingerprint, pixel): color for fingerprint, pixel in keys}
    palette_changes, sector_changes = (profile_edits(previous_profile, digest)
                                       if previous_profile is not None else ({}, {}))
    for index in indices:
        palette_changes.pop((form, index), None)
    sector_changes.update(edits)
    return sector_profile_bytes(catalog, sector_changes, palette_changes), {
        "source_pixels": len(keys),
        "tile_rules": len({fingerprint for fingerprint, _ in keys}),
        "preserved_palette_edits": len(palette_changes),
        "preserved_sector_edits": len(sector_changes) - len(edits),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--catalog", required=True, type=Path)
    parser.add_argument("--form", required=True, choices=FORMS)
    parser.add_argument("--palette-index", required=True, type=int, action="append",
                        help="raw 4bpp OBJ index (not the shifted preview index)")
    parser.add_argument("--color", required=True, help="uniform RRGGBB color")
    parser.add_argument("--palette-profile", type=Path,
                        help="existing local MQ3MCL01/02 profile whose other edits should be kept")
    parser.add_argument("--pose-catalog", type=Path,
                        help="local ROM-derived pose catalog for a differential F8 audit")
    parser.add_argument("--audit-capture", type=Path,
                        help="local F8 capture to audit before writing the profile")
    parser.add_argument("--section-out", type=Path,
                        help="private section catalog for a future local editor")
    parser.add_argument("--section-name", help="label of the selected section")
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    ensure_private_output(args.out)
    if args.out.exists():
        parser.error("profile output already exists")
    if bool(args.pose_catalog) != bool(args.audit_capture):
        parser.error("provide --pose-catalog and --audit-capture together")
    if bool(args.section_out) != bool(args.section_name):
        parser.error("provide --section-out and --section-name together")
    if args.section_out:
        ensure_private_output(args.section_out)
        if args.section_out.exists():
            parser.error("section catalog output already exists")
        if not args.audit_capture:
            parser.error("section catalog requires a differential F8 audit")
    try:
        rom = args.rom.read_bytes()
        graphics_index = json.loads(args.graphics_index.read_text(encoding="utf-8"))
        catalog = json.loads(args.catalog.read_text(encoding="utf-8"))
        indices = set(args.palette_index)
        content, stats = uniform_bank_profile(
            rom, graphics_index, catalog,
            args.form, indices, gba_color(args.color),
            args.palette_profile.read_bytes() if args.palette_profile else None)
        if args.audit_capture:
            audit = audit_capture(
                rom, graphics_index,
                json.loads(args.pose_catalog.read_text(encoding="utf-8")),
                catalog, args.form, indices, args.audit_capture)
            print("differential OBJ audit:", audit)
            if (audit.get("matched_frames", 0) == 0 or
                    audit.get("unmatched_frames", 0) or
                    audit.get("targeted_pixels_outside", 0) or
                    audit.get("actor_pixels_uncovered", 0)):
                parser.error("F8 differential audit did not pass")
        sections = (uniform_section_catalog(rom, graphics_index, args.form,
                                            args.section_name, indices)
                    if args.section_out else None)
    except (ValueError, KeyError) as error:
        parser.error(str(error))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(content)
    if sections is not None:
        args.section_out.parent.mkdir(parents=True, exist_ok=True)
        args.section_out.write_text(json.dumps(sections, ensure_ascii=False,
                                              indent=2) + "\n", encoding="utf-8")
        print(f"private section catalog: {args.section_out}")
    print(f"private profile: {args.out}")
    print(stats)


if __name__ == "__main__":
    main()
