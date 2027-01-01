"""Inventory candidate animation outputs of a locally identified ROM selector.

Table pointers and output stay private. A table entry is a possible output,
not evidence that the game can reach it from any particular state.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

from character_frames import ensure_private_output
from rom_character_poses import rom_pointer


def selector_inventory(rom: bytes, catalog: dict, variants: dict,
                       master_offset: int) -> dict:
    rom_hash = hashlib.sha256(rom).hexdigest()
    if (catalog.get("rom_sha256") != rom_hash or
            variants.get("rom_sha256") != rom_hash):
        raise ValueError("ROM hash does not match the private catalogs")
    forms = catalog["forms"]
    if not forms or {form["type"] for form in forms} != {
            form["type"] for form in variants["forms"]}:
        raise ValueError("pose and variant catalogs have different forms")
    pointers = {form["type"]: rom_pointer(rom, master_offset + 4 * form["type"])
                for form in forms}
    ordered = sorted(set(pointers.values()))
    differences = {end - start for start, end in zip(ordered, ordered[1:])}
    if len(ordered) < 2 or len(differences) != 1:
        raise ValueError("selector tables do not have a uniform bounded size")
    table_size = differences.pop()
    if not 0 < table_size <= 256 or ordered[-1] + table_size > len(rom):
        raise ValueError("selector table size is outside ROM bounds")
    dependent_by_type = {
        form["type"]: {pose["animation"] for pose in form["dependent_poses"]}
        for form in variants["forms"]}
    result = []
    for form in forms:
        type_number = form["type"]
        data = rom[pointers[type_number]:pointers[type_number] + table_size]
        animation_count = len(form["animations"])
        if not animation_count or any(value & 1 or value // 2 >= animation_count
                                      for value in data):
            raise ValueError(f"type {type_number}: invalid selector animation index")
        candidates = sorted({value // 2 for value in data})
        dependent = dependent_by_type[type_number]
        dependent_slots = {
            str(index): [slot for slot, value in enumerate(data)
                         if value // 2 == index]
            for index in sorted(dependent & set(candidates))}
        result.append({"type": type_number, "table_offset": pointers[type_number],
                       "slot_values": list(data),
                       "candidate_animations": candidates,
                       "dependent_present": sorted(dependent & set(candidates)),
                       "dependent_absent": sorted(dependent - set(candidates)),
                       "dependent_selector_slots": dependent_slots})
    return {"format": 1, "rom_sha256": rom_hash, "table_size": table_size,
            "forms": result}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--pose-catalog", required=True, type=Path)
    parser.add_argument("--variant-catalog", required=True, type=Path)
    parser.add_argument("--selector-master-offset", required=True,
                        type=lambda value: int(value, 0))
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    ensure_private_output(args.out)
    if args.out.exists():
        parser.error("selector inventory output already exists")
    try:
        inventory = selector_inventory(
            args.rom.read_bytes(),
            json.loads(args.pose_catalog.read_text(encoding="utf-8")),
            json.loads(args.variant_catalog.read_text(encoding="utf-8")),
            args.selector_master_offset)
    except (KeyError, ValueError) as error:
        parser.error(str(error))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(inventory, indent=2) + "\n", encoding="utf-8")
    for form in inventory["forms"]:
        print(f"type {form['type']}: {len(form['candidate_animations'])} table outputs; "
              f"dependent present={form['dependent_present']}; "
              f"dependent absent={form['dependent_absent']}")
    print(f"private selector inventory: {args.out}")


if __name__ == "__main__":
    main()
