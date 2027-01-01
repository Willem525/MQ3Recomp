"""Build a private Mickey form detector from local GBA video captures.

The output contains fingerprints derived from the user's ROM and must remain
on that computer. No captures, tile bytes, or fingerprints belong in releases.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct

from character_frames import Snapshot, ensure_private_output, read_capture, tile_hash
from rom_character_part_assignments import audit_assignments


FORMS = ("base", "knight", "climber", "magician")
TILE_COUNT = 64
TILE_BYTES = 32


def frame_signatures(snapshot: Snapshot) -> set[int]:
    begin = 0x10000
    result = set()
    for index in range(TILE_COUNT):
        tile = snapshot.vram[begin + index * TILE_BYTES:begin + (index + 1) * TILE_BYTES]
        if any(tile):
            result.add(tile_hash(tile))
    return result


def bank_signatures(rom: bytes, index: dict, rom_hash: str) -> dict[str, set[int]]:
    """Fingerprint every tile in the privately indexed graphics banks."""
    if index.get("format") != 1 or index.get("rom_sha256") != rom_hash.lower():
        raise ValueError("graphics index does not match the local ROM")
    entries = {}
    for entry in index.get("entries", []):
        label = entry.get("label")
        form = label.removeprefix("mickey_") if isinstance(label, str) else None
        if form in FORMS:
            entries[form] = entry
    if set(entries) != set(FORMS):
        raise ValueError("graphics index lacks a Mickey form")
    signatures = {}
    for form in FORMS:
        entry = entries[form]
        begin = entry["bank_offset"] + 4
        size = entry["bank_size"]
        boundaries = entry.get("boundaries")
        if (begin < 4 or size <= 0 or size % TILE_BYTES or begin + size > len(rom) or
                int.from_bytes(rom[begin - 4:begin], "little") != size or
                not isinstance(boundaries, list) or len(boundaries) < 2 or
                boundaries[0] != 0 or boundaries[-1] != size or
                any(a > b or a % TILE_BYTES for a, b in zip(boundaries, boundaries[1:]))):
            raise ValueError(f"invalid graphics bank index for {form}")
        signatures[form] = {tile_hash(tile) for position in range(begin, begin + size, TILE_BYTES)
                            if any(tile := rom[position:position + TILE_BYTES])}
    return signatures


def make_catalog(captures: dict[str, list[Path]], rom_hash: str,
                 source_signatures: dict[str, set[int]] | None = None) -> dict:
    if set(captures) != set(FORMS) or any(not captures[form] for form in FORMS):
        raise ValueError("one or more captures are required for every Mickey form")
    observed = {}
    frame_counts = {}
    for form in FORMS:
        signatures = set()
        count = 0
        for path in captures[form]:
            for _, snapshot in read_capture(path):
                signatures.update(frame_signatures(snapshot))
                count += 1
        observed[form] = signatures
        frame_counts[form] = count
    source = source_signatures if source_signatures is not None else observed
    if set(source) != set(FORMS):
        raise ValueError("source signatures lack a Mickey form")
    unique = {
        form: source[form] - set().union(*(source[other] for other in FORMS if other != form))
        for form in FORMS
    }
    if any(len(unique[form]) < 2 for form in FORMS):
        raise ValueError("captures do not provide two distinct tile fingerprints for every form")
    return {"format": 1, "character": "Mickey", "rom_sha256": rom_hash.lower(),
            "fingerprint_source": "rom_banks" if source_signatures is not None else "captures",
            "first_obj_tile": 0, "tile_count": TILE_COUNT,
            "forms": {form: {"captured_frames": frame_counts[form],
                             "unique_tile_hashes": [f"{value:016x}" for value in sorted(unique[form])]}
                      for form in FORMS}}


def classify(snapshot: Snapshot, catalog: dict) -> tuple[str | None, dict[str, int]]:
    signatures = frame_signatures(snapshot)
    scores = {form: len(signatures & {int(value, 16) for value in catalog["forms"][form]["unique_tile_hashes"]})
              for form in FORMS}
    ranked = sorted(scores, key=scores.get, reverse=True)
    if scores[ranked[0]] < 2 or scores[ranked[0]] == scores[ranked[1]]:
        return None, scores
    return ranked[0], scores


def gba_color(rgb_hex: str) -> int:
    if len(rgb_hex) != 6:
        raise ValueError("use six RGB hexadecimal digits")
    try:
        channels = bytes.fromhex(rgb_hex)
    except ValueError as exc:
        raise ValueError("use six RGB hexadecimal digits") from exc
    red, green, blue = ((value * 31 + 127) // 255 for value in channels)
    return red | (green << 5) | (blue << 10)


def write_runtime_profile(catalog: dict, changes: dict[tuple[str, int], int], output: Path) -> None:
    ensure_private_output(output)
    if catalog.get("format") != 1 or catalog.get("character") != "Mickey" or catalog.get("tile_count") != TILE_COUNT:
        raise ValueError("incompatible Mickey form catalog")
    rom_hash = bytes.fromhex(catalog["rom_sha256"])
    if len(rom_hash) != 32:
        raise ValueError("invalid ROM hash")
    content = bytearray(b"MQ3MCL01" + rom_hash)
    for form in FORMS:
        signatures = [int(value, 16) for value in catalog["forms"][form]["unique_tile_hashes"]]
        if len(signatures) > 2048 or signatures != sorted(set(signatures)):
            raise ValueError("invalid form fingerprints")
        content += struct.pack("<H", len(signatures))
        for value in signatures:
            content += struct.pack("<Q", value)
        mask = 0
        colors = [0] * 16
        for (name, index), color in changes.items():
            if name == form:
                if index < 1 or index > 15 or color < 0 or color > 0x7FFF:
                    raise ValueError("invalid GBA OBJ color replacement")
                mask |= 1 << index
                colors[index] = color
        content += struct.pack("<H16H", mask, *colors)
    if any(form not in FORMS for form, _ in changes):
        raise ValueError("unknown Mickey form in color changes")
    if output.exists():
        raise ValueError("profile output already exists")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(content)


def sector_profile_bytes(catalog: dict,
                         edits: dict[tuple[str, int, int], int],
                         palette_changes: dict[tuple[str, int], int] | None = None) -> bytes:
    """Encode private per-tile-pixel colors without bundling source tile bytes."""
    if (catalog.get("format") != 1 or catalog.get("character") != "Mickey" or
            catalog.get("tile_count") != TILE_COUNT):
        raise ValueError("incompatible Mickey form catalog")
    try:
        rom_hash = bytes.fromhex(catalog["rom_sha256"])
    except (KeyError, ValueError) as error:
        raise ValueError("invalid ROM hash") from error
    if len(rom_hash) != 32:
        raise ValueError("invalid ROM hash")
    grouped = {form: {} for form in FORMS}
    for (form, fingerprint, pixel), color in edits.items():
        if (form not in grouped or not 0 <= fingerprint <= 0xFFFFFFFFFFFFFFFF or
                not 0 <= pixel < 64 or not 0 <= color <= 0x7FFF):
            raise ValueError("invalid sector pixel or color")
        group = grouped[form]
        key = (fingerprint, color)
        group[key] = group.get(key, 0) | (1 << pixel)
    palette_changes = {} if palette_changes is None else palette_changes
    for (form, index), color in palette_changes.items():
        if form not in FORMS or not 1 <= index <= 15 or not 0 <= color <= 0x7FFF:
            raise ValueError("invalid GBA OBJ palette replacement")
    content = bytearray(b"MQ3MCL02" + rom_hash)
    for form in FORMS:
        signatures = [int(value, 16) for value in catalog["forms"][form]["unique_tile_hashes"]]
        if len(signatures) > 2048 or signatures != sorted(set(signatures)):
            raise ValueError("invalid form fingerprints")
        content += struct.pack("<H", len(signatures))
        for fingerprint in signatures:
            content += struct.pack("<Q", fingerprint)
        mask = 0
        colors = [0] * 16
        for (name, index), color in palette_changes.items():
            if name == form:
                mask |= 1 << index
                colors[index] = color
        content += struct.pack("<H16H", mask, *colors)
        rules = sorted(grouped[form].items())
        if len(rules) > 16384:
            raise ValueError("too many sector rules")
        content += struct.pack("<H", len(rules))
        for (fingerprint, color), mask in rules:
            content += struct.pack("<QQH", fingerprint, mask, color)
    return bytes(content)


def profile_edits(content: bytes, rom_hash: str
                  ) -> tuple[dict[tuple[str, int], int],
                             dict[tuple[str, int, int], int]]:
    """Read either local profile format without retaining old form signatures."""
    try:
        digest = bytes.fromhex(rom_hash)
    except ValueError as error:
        raise ValueError("invalid ROM hash") from error
    if (len(digest) != 32 or len(content) < 40 or
            content[:8] not in (b"MQ3MCL01", b"MQ3MCL02") or
            content[8:40] != digest):
        raise ValueError("existing profile does not match this ROM")
    sectors = content[:8] == b"MQ3MCL02"
    offset = 40
    palette_changes: dict[tuple[str, int], int] = {}
    sector_changes: dict[tuple[str, int, int], int] = {}

    def read(layout: str) -> tuple[int, ...]:
        nonlocal offset
        size = struct.calcsize(layout)
        if offset + size > len(content):
            raise ValueError("truncated character profile")
        result = struct.unpack_from(layout, content, offset)
        offset += size
        return result

    for form in FORMS:
        count, = read("<H")
        if count > 2048:
            raise ValueError("too many form signatures")
        hashes = read(f"<{count}Q")
        if tuple(sorted(set(hashes))) != hashes:
            raise ValueError("unsorted form signatures")
        mask, *colors = read("<H16H")
        if mask & 1 or any(color > 0x7FFF for color in colors):
            raise ValueError("invalid palette colors")
        for index in range(1, 16):
            if mask & (1 << index):
                palette_changes[(form, index)] = colors[index]
        if sectors:
            rule_count, = read("<H")
            if rule_count > 16384:
                raise ValueError("too many sector rules")
            previous_hash = 0
            for rule in range(rule_count):
                fingerprint, pixels, color = read("<QQH")
                if (not pixels or color > 0x7FFF or
                        (rule and fingerprint < previous_hash)):
                    raise ValueError("invalid sector rule")
                previous_hash = fingerprint
                for pixel in range(64):
                    if pixels & (1 << pixel):
                        key = (form, fingerprint, pixel)
                        if key in sector_changes:
                            raise ValueError("overlapping sector rules")
                        sector_changes[key] = color
    if offset != len(content):
        raise ValueError("trailing character profile data")
    return palette_changes, sector_changes


def profile_from_sections(catalog: dict, pose_catalog: dict,
                          sections: list[dict],
                          colors: dict[tuple[str, str], int]) -> bytes:
    """Encode only complete, disjoint private section surveys for this ROM."""
    if (not sections or not colors or
            pose_catalog.get("rom_sha256") != catalog.get("rom_sha256")):
        raise ValueError("section catalogs are missing or belong to another ROM")
    forms_by_type = {form["type"]: form for form in pose_catalog.get("forms", [])}
    edits: dict[tuple[str, int, int], int] = {}
    owners: dict[tuple[str, int, int], str] = {}
    surveyed: set[tuple[str, str]] = set()
    for section in sections:
        label = section.get("form")
        form = label.removeprefix("mickey_") if isinstance(label, str) and label.startswith("mickey_") else None
        name = section.get("section")
        type_number = section.get("type")
        identity = (form, name)
        if (section.get("format") != 1 or
                section.get("rom_sha256") != catalog.get("rom_sha256") or
                form not in FORMS or not isinstance(name, str) or not name or
                identity in surveyed or identity not in colors or
                type(type_number) is not int or type_number not in forms_by_type or
                type(colors[identity]) is not int or not 0 <= colors[identity] <= 0x7FFF):
            raise ValueError("invalid or duplicate section survey")
        reference = forms_by_type[type_number]
        if reference.get("label") != label:
            raise ValueError("section form does not match pose catalog")
        expected = [(animation["number"], frame, pose["graphic_pair"],
                     pose["descriptor_offset"])
                    for animation in reference["animations"]
                    for frame, pose in enumerate(animation["poses"])]
        poses = section.get("poses")
        if not isinstance(poses, list) or len(poses) != len(expected):
            raise ValueError("section survey omits animation poses")
        coverage = section.get("coverage")
        if (not isinstance(coverage, dict) or coverage.get("complete") is not True or
                any(coverage.get(key) != 0 for key in
                    ("ambiguous", "needs_prior_animation", "conflicting_source_keys")) or
                section.get("conflicts")):
            raise ValueError("section survey has unresolved poses or conflicts")
        selected = absent = 0
        for pose, signature in zip(poses, expected):
            if (pose.get("animation"), pose.get("frame"),
                    pose.get("graphic_pair"), pose.get("descriptor_offset")) != signature:
                raise ValueError("section pose does not match ROM catalog")
            status = pose.get("status")
            if status not in ("selected", "absent"):
                raise ValueError("section pose is not classified")
            keys = pose.get("source_keys", [])
            if not isinstance(keys, list) or (status == "selected") != bool(keys):
                raise ValueError("section pose has invalid source keys")
            selected += status == "selected"
            absent += status == "absent"
            for key in keys:
                if (not isinstance(key, list) or len(key) != 3 or
                        not isinstance(key[0], str) or len(key[0]) != 16 or
                        type(key[1]) is not int or not 0 <= key[1] < 64 or
                        key[2] is not False):
                    raise ValueError("invalid section pixel key")
                try:
                    fingerprint = int(key[0], 16)
                except ValueError as error:
                    raise ValueError("invalid section tile fingerprint") from error
                pixel_key = (form, fingerprint, key[1])
                if pixel_key in owners and owners[pixel_key] != name:
                    raise ValueError("two sections share one source pixel")
                owners[pixel_key] = name
                edits[pixel_key] = colors[identity]
        if (not selected or coverage.get("classified") != selected or
                coverage.get("absent") != absent):
            raise ValueError("section coverage count disagrees with poses")
        surveyed.add(identity)
    if surveyed != set(colors):
        raise ValueError("color assignments do not match section surveys")
    return sector_profile_bytes(catalog, edits)


def profile_from_part_assignments(
        catalog: dict, pose_catalog: dict,
        part_catalogs: list[tuple[dict, dict]],
        changes: dict[tuple[str, str] | tuple[str, str, int], int]) -> bytes:
    """Recolor a complete named part uniformly or one palette shade within it.

    A (form, part) edit flattens all shades in that part, including its outline.
    A (form, part, palette_index) edit changes just one 4bpp OBJ palette entry.
    Both modes for the same part are mutually exclusive.
    """
    if (not part_catalogs or not changes or
            pose_catalog.get("rom_sha256") != catalog.get("rom_sha256")):
        raise ValueError("part catalogs are missing or belong to another ROM")
    uniform_parts = set()
    shaded_parts = set()
    for edit, color in changes.items():
        if (not isinstance(edit, tuple) or len(edit) not in (2, 3) or
                edit[0] not in FORMS or not isinstance(edit[1], str) or not edit[1] or
                type(color) is not int or not 0 <= color <= 0x7FFF or
                (len(edit) == 3 and (type(edit[2]) is not int or
                                     not 1 <= edit[2] <= 15))):
            raise ValueError("invalid part color edit")
        (uniform_parts if len(edit) == 2 else shaded_parts).add(edit[:2])
    if uniform_parts & shaded_parts:
        raise ValueError("uniform and shade edits conflict within one part")
    references = {form["type"]: form for form in pose_catalog.get("forms", [])}
    seen_forms = set()
    edits: dict[tuple[str, int, int], int] = {}
    observed_edits = set()
    for inventory, assignments in part_catalogs:
        if inventory.get("rom_sha256") != catalog.get("rom_sha256"):
            raise ValueError("part inventory belongs to another ROM")
        label = inventory.get("form")
        form = label.removeprefix("mickey_") if isinstance(label, str) and label.startswith("mickey_") else None
        type_number = inventory.get("type")
        if (form not in FORMS or form in seen_forms or
                type(type_number) is not int or type_number not in references or
                references[type_number].get("label") != label):
            raise ValueError("invalid or duplicate Mickey part catalog")
        expected = [(animation["number"], frame, pose["graphic_pair"],
                     pose["descriptor_offset"])
                    for animation in references[type_number]["animations"]
                    for frame, pose in enumerate(animation["poses"])]
        poses = inventory.get("poses")
        if (not isinstance(poses, list) or len(poses) != len(expected) or
                any((pose.get("animation"), pose.get("frame"),
                     pose.get("graphic_pair"), pose.get("descriptor_offset")) != signature
                    for pose, signature in zip(poses, expected))):
            raise ValueError("part inventory omits or changes a ROM pose")
        if not audit_assignments(inventory, assignments)["complete"]:
            raise ValueError("part assignment has unmapped poses or conflicting pixels")
        for pose, labeled in zip(poses, assignments["poses"]):
            for component in pose["components"]:
                part = labeled["labels"][str(component["id"])]
                palette_index = component["palette_index"] - 1  # private OBJ map reserves zero
                uniform = (form, part)
                edit = uniform if uniform in changes else (form, part, palette_index)
                if edit not in changes:
                    continue
                if not 1 <= palette_index <= 15 or component.get("unsupported_pixels", 0):
                    raise ValueError("edited part uses an unsupported OBJ palette")
                replacement = changes[edit]
                observed_edits.add(edit)
                for key in component["source_keys"]:
                    if (not isinstance(key, list) or len(key) != 3 or
                            not isinstance(key[0], str) or len(key[0]) != 16 or
                            type(key[1]) is not int or not 0 <= key[1] < 64 or
                            key[2] is not False):
                        raise ValueError("invalid part pixel key")
                    try:
                        fingerprint = int(key[0], 16)
                    except ValueError as error:
                        raise ValueError("invalid part tile fingerprint") from error
                    pixel = (form, fingerprint, key[1])
                    previous = edits.setdefault(pixel, replacement)
                    if previous != replacement:
                        raise ValueError("part color rules conflict on one source pixel")
        seen_forms.add(form)
    if observed_edits != set(changes):
        raise ValueError("one or more edited part shades are absent from mapped poses")
    return sector_profile_bytes(catalog, edits)


def write_sector_profile(catalog: dict, edits: dict[tuple[str, int, int], int],
                         output: Path) -> None:
    ensure_private_output(output)
    content = sector_profile_bytes(catalog, edits)
    if output.exists():
        raise ValueError("profile output already exists")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(content)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path, help="user's local BMQE ROM")
    parser.add_argument("--graphics-index", type=Path,
                        help="private catalog produced by rom_character_banks.py")
    parser.add_argument("--capture", nargs=2, action="append", required=True,
                        metavar=("FORM", "BIN"), help="repeat for base, knight, climber and magician")
    parser.add_argument("--out", required=True, type=Path, help="private JSON under ignored build-* or outside repo")
    parser.add_argument("--color", nargs=3, action="append", metavar=("FORM", "INDEX", "RRGGBB"),
                        help="optional Mickey palette replacement, repeatable")
    parser.add_argument("--profile-out", type=Path, help="private binary profile for the runtime")
    args = parser.parse_args()
    ensure_private_output(args.out)
    captures = {form: [] for form in FORMS}
    for form, path in args.capture:
        if form not in captures:
            parser.error(f"unknown form: {form}")
        captures[form].append(Path(path))
    rom = args.rom.read_bytes()
    rom_hash = hashlib.sha256(rom).hexdigest()
    source = None
    if args.graphics_index:
        index = json.loads(args.graphics_index.read_text(encoding="utf-8"))
        source = bank_signatures(rom, index, rom_hash)
    catalog = make_catalog(captures, rom_hash, source)
    if args.out.exists():
        parser.error("output already exists; choose a new private file")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    if args.profile_out is not None:
        changes = {}
        for form, index, rgb in args.color or []:
            try:
                changes[(form, int(index))] = gba_color(rgb)
            except ValueError as exc:
                parser.error(str(exc))
        write_runtime_profile(catalog, changes, args.profile_out)
        print(args.profile_out)
    elif args.color:
        parser.error("--color requires --profile-out")
    print(args.out)
    for form in FORMS:
        print(form, "frames", catalog["forms"][form]["captured_frames"],
              "unique tile fingerprints", len(catalog["forms"][form]["unique_tile_hashes"]))


if __name__ == "__main__":
    main()
