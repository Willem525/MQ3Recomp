"""Apply a color to one audited, local character section without reading ROM art.

The section catalog and profile contain game-derived fingerprints. Keep both
private. This tool validates the section masks and preserves other edits in an
existing palette or sector profile.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from character_forms import FORMS, gba_color, profile_edits, sector_profile_bytes
from character_frames import ensure_private_output


def apply_section(catalog: dict, sections: dict, form: str, name: str,
                  color: int, previous_profile: bytes | None = None
                  ) -> tuple[bytes, dict[str, int]]:
    if not isinstance(catalog, dict) or not isinstance(sections, dict):
        raise ValueError("invalid section catalog")
    rom_hash = catalog.get("rom_sha256")
    if (catalog.get("format") != 1 or catalog.get("character") != "Mickey" or
            catalog.get("fingerprint_source") != "rom_banks" or
            catalog.get("tile_count") != 64 or
            sections.get("format") != 1 or sections.get("rom_sha256") != rom_hash or
            form not in FORMS or not name or type(color) is not int or
            not 0 <= color <= 0x7FFF):
        raise ValueError("section and form catalog do not match")
    entries = sections.get("sections")
    if not isinstance(entries, list) or not entries:
        raise ValueError("section catalog is empty")
    selected = None
    owners: dict[tuple[str, int, int], str] = {}
    selected_keys: set[tuple[str, int, int]] = set()
    for entry in entries:
        if not isinstance(entry, dict):
            raise ValueError("invalid section entry")
        entry_form, entry_name = entry.get("form"), entry.get("name")
        indices = entry.get("preview_palette_indices")
        rules = entry.get("rules")
        if (entry_form not in FORMS or not isinstance(entry_name, str) or
                not entry_name or not isinstance(indices, list) or
                not indices or
                any(type(index) is not int or not 1 <= index <= 15 for index in indices) or
                sorted(set(indices)) != indices or
                not isinstance(rules, list) or not 0 < len(rules) <= 16384):
            raise ValueError("invalid section entry")
        current_keys: set[tuple[str, int, int]] = set()
        previous_hash = -1
        for rule in rules:
            try:
                fingerprint = int(rule["tile_hash"], 16)
                pixels = int(rule["pixel_mask"], 16)
            except (KeyError, TypeError, ValueError) as error:
                raise ValueError("invalid section rule") from error
            if (len(rule["tile_hash"]) != 16 or len(rule["pixel_mask"]) != 16 or
                    not 0 <= fingerprint <= 0xFFFFFFFFFFFFFFFF or
                    not 0 < pixels <= 0xFFFFFFFFFFFFFFFF or fingerprint <= previous_hash):
                raise ValueError("invalid or unsorted section rule")
            previous_hash = fingerprint
            for pixel in range(64):
                if pixels & (1 << pixel):
                    key = (entry_form, fingerprint, pixel)
                    if key in owners:
                        raise ValueError("overlapping character sections")
                    owners[key] = entry_name
                    current_keys.add(key)
        if (entry_form, entry_name) == (form, name):
            if selected is not None:
                raise ValueError("duplicate section label")
            selected = entry
            selected_keys = current_keys
    if selected is None:
        raise ValueError("section was not found")
    palette_changes, sector_changes = (profile_edits(previous_profile, rom_hash)
                                       if previous_profile is not None else ({}, {}))
    for index in selected["preview_palette_indices"]:
        palette_changes.pop((form, index), None)
    for key in selected_keys:
        sector_changes[key] = color
    output = sector_profile_bytes(catalog, sector_changes, palette_changes)
    return output, {
        "section_pixels": len(selected_keys),
        "preserved_palette_edits": len(palette_changes),
        "other_sector_pixels": len(sector_changes) - len(selected_keys),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path, required=True)
    parser.add_argument("--sections", type=Path, required=True)
    parser.add_argument("--form", choices=FORMS, required=True)
    parser.add_argument("--section", required=True)
    parser.add_argument("--color", required=True, help="uniform RRGGBB color")
    parser.add_argument("--previous-profile", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    ensure_private_output(args.out)
    if args.out.exists():
        parser.error("profile output already exists")
    try:
        content, stats = apply_section(
            json.loads(args.catalog.read_text(encoding="utf-8")),
            json.loads(args.sections.read_text(encoding="utf-8")),
            args.form, args.section, gba_color(args.color),
            args.previous_profile.read_bytes() if args.previous_profile else None)
    except (ValueError, KeyError) as error:
        parser.error(str(error))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(content)
    print(f"private profile: {args.out}")
    print(stats)


if __name__ == "__main__":
    main()
