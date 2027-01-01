"""Synthetic fingerprints and form classification; no game graphics."""

from copy import deepcopy
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from character_frames import RECORD_SIZE, Snapshot
from character_forms import (FORMS, bank_signatures, classify, make_catalog,
                             profile_from_part_assignments,
                             profile_from_sections, sector_profile_bytes,
                             tile_hash)


def snapshot_for(form_number: int) -> Snapshot:
    vram = bytearray(98304)
    for tile_number, value in enumerate((form_number + 1, form_number + 11, 99)):
        vram[0x10000 + tile_number * 32:0x10000 + (tile_number + 1) * 32] = bytes([value]) * 32
    return Snapshot(bytes(224), bytes(1024), bytes(1024), bytes(vram))


def record(snapshot: Snapshot) -> bytes:
    data = struct.pack("<QHHBB", 0, 0, 0, 0, 0) + snapshot.registers + snapshot.oam + snapshot.palette + snapshot.vram
    return data + bytes(RECORD_SIZE - len(data))


class CharacterFormsTests(unittest.TestCase):
    def test_fnv_64_known_vector(self):
        self.assertEqual(tile_hash(b"hello"), 0xA430D84680AABD0B)

    def test_catalog_identifies_four_synthetic_forms(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            captures = {}
            for number, form in enumerate(FORMS):
                path = root / f"{form}.bin"
                path.write_bytes(b"MQ3VID04" + struct.pack("<I", 1) + record(snapshot_for(number)))
                captures[form] = [path]
            catalog = make_catalog(captures, "a" * 64)
            for number, form in enumerate(FORMS):
                self.assertEqual(classify(snapshot_for(number), catalog)[0], form)
                self.assertEqual(len(catalog["forms"][form]["unique_tile_hashes"]), 2)
            blank = Snapshot(bytes(224), bytes(1024), bytes(1024), bytes(98304))
            self.assertIsNone(classify(blank, catalog)[0])

    def test_rom_bank_fingerprints_cover_uncaptured_tiles(self):
        rom = bytearray(2048)
        entries = []
        for number, form in enumerate(FORMS):
            offset = 128 + number * 384
            struct.pack_into("<I", rom, offset, 128)
            for tile, value in enumerate((number + 1, number + 11, number + 21, 99)):
                rom[offset + 4 + tile * 32:offset + 4 + (tile + 1) * 32] = bytes([value]) * 32
            entries.append({"label": form, "bank_offset": offset, "bank_size": 128,
                            "boundaries": [0, 64, 128]})
        signatures = bank_signatures(bytes(rom), {"format": 1, "rom_sha256": "a" * 64,
                                                   "entries": entries}, "a" * 64)
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            captures = {}
            for number, form in enumerate(FORMS):
                path = root / f"{form}.bin"
                path.write_bytes(b"MQ3VID04" + struct.pack("<I", 1) + record(snapshot_for(number)))
                captures[form] = [path]
            catalog = make_catalog(captures, "a" * 64, signatures)
            self.assertEqual(catalog["fingerprint_source"], "rom_banks")
            for number, form in enumerate(FORMS):
                vram = bytearray(98304)
                for tile, value in enumerate((number + 11, number + 21)):
                    vram[0x10000 + tile * 32:0x10000 + (tile + 1) * 32] = bytes([value]) * 32
                frame = Snapshot(bytes(224), bytes(1024), bytes(1024), bytes(vram))
                self.assertEqual(classify(frame, catalog)[0], form)

    def test_sector_profile_encodes_disjoint_pixels_and_colors(self):
        catalog = {"format": 1, "character": "Mickey", "tile_count": 64,
                   "rom_sha256": "aa" * 32,
                   "forms": {form: {"unique_tile_hashes": ["0000000000000001",
                                                               "0000000000000002"]}
                             for form in FORMS}}
        output = sector_profile_bytes(
            catalog, {("knight", 1, 0): 0x03E0,
                      ("knight", 1, 1): 0x03E0,
                      ("knight", 1, 2): 0x7C00})
        self.assertEqual(output[:8], b"MQ3MCL02")
        self.assertEqual(output[8:40], bytes.fromhex("aa" * 32))
        cursor = 40
        for form in FORMS:
            count = struct.unpack_from("<H", output, cursor)[0]
            cursor += 2 + count * 8 + 34
            rules = struct.unpack_from("<H", output, cursor)[0]
            cursor += 2
            if form == "knight":
                self.assertEqual(rules, 2)
                self.assertEqual(struct.unpack_from("<QQH", output, cursor),
                                 (1, 0b11, 0x03E0))
                self.assertEqual(struct.unpack_from("<QQH", output, cursor + 18),
                                 (1, 0b100, 0x7C00))
            else:
                self.assertEqual(rules, 0)
            cursor += rules * 18
        self.assertEqual(cursor, len(output))
        with self.assertRaisesRegex(ValueError, "invalid sector"):
            sector_profile_bytes(catalog, {("knight", 1, 64): 1})

    def test_section_profile_requires_all_poses_and_disjoint_sections(self):
        catalog = {"format": 1, "character": "Mickey", "tile_count": 64,
                   "rom_sha256": "aa" * 32,
                   "forms": {form: {"unique_tile_hashes": ["0000000000000001",
                                                               "0000000000000002"]}
                             for form in FORMS}}
        poses = {"rom_sha256": "aa" * 32,
                 "forms": [{"type": 3, "label": "mickey_knight",
                            "animations": [{"number": 0, "poses": [
                                {"graphic_pair": 4, "descriptor_offset": 40},
                                {"graphic_pair": 5, "descriptor_offset": 50}]}]}]}
        section = {"format": 1, "rom_sha256": "aa" * 32, "type": 3,
                   "form": "mickey_knight", "section": "shield",
                   "coverage": {"complete": True, "classified": 1, "absent": 1,
                                "ambiguous": 0, "needs_prior_animation": 0,
                                "conflicting_source_keys": 0},
                   "conflicts": [], "poses": [
                       {"animation": 0, "frame": 0, "graphic_pair": 4,
                        "descriptor_offset": 40, "status": "selected",
                        "source_keys": [["0000000000000001", 3, False]]},
                       {"animation": 0, "frame": 1, "graphic_pair": 5,
                        "descriptor_offset": 50, "status": "absent"}]}
        encoded = profile_from_sections(catalog, poses, [section],
                                        {("knight", "shield"): 0x03E0})
        self.assertEqual(encoded[:8], b"MQ3MCL02")
        incomplete = deepcopy(section)
        incomplete["coverage"]["complete"] = False
        with self.assertRaisesRegex(ValueError, "unresolved"):
            profile_from_sections(catalog, poses, [incomplete],
                                  {("knight", "shield"): 0x03E0})
        omitted = deepcopy(section)
        omitted["poses"].pop()
        with self.assertRaisesRegex(ValueError, "omits"):
            profile_from_sections(catalog, poses, [omitted],
                                  {("knight", "shield"): 0x03E0})
        feather = deepcopy(section)
        feather["section"] = "feather"
        with self.assertRaisesRegex(ValueError, "share one source pixel"):
            profile_from_sections(catalog, poses, [section, feather],
                                  {("knight", "shield"): 0x03E0,
                                   ("knight", "feather"): 0x7C00})

    def test_complete_part_atlas_recolors_one_shade_across_poses(self):
        catalog = {"format": 1, "character": "Mickey", "tile_count": 64,
                   "rom_sha256": "aa" * 32,
                   "forms": {form: {"unique_tile_hashes": ["0000000000000001",
                                                               "0000000000000002"]}
                             for form in FORMS}}
        poses = {"rom_sha256": "aa" * 32,
                 "forms": [{"type": 3, "label": "mickey_knight",
                            "animations": [{"number": 0, "poses": [
                                {"graphic_pair": 4, "descriptor_offset": 40},
                                {"graphic_pair": 5, "descriptor_offset": 50}]}]}]}
        inventory = {"format": 1, "rom_sha256": "aa" * 32,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": 0, "frame": frame,
                          "graphic_pair": 4 + frame,
                          "descriptor_offset": 40 + frame * 10,
                          "status": "rendered", "components": [
                              {"id": 0, "palette_index": 4, "area": 1,
                               "source_keys": [[f"{frame + 1:016x}", frame, False]]}]}
                         for frame in range(2)]}
        assignments = {"format": 1, "rom_sha256": "aa" * 32,
                       "type": 3, "form": "mickey_knight", "parts": ["shield"],
                       "poses": [{"animation": pose["animation"], "frame": pose["frame"],
                                  "graphic_pair": pose["graphic_pair"],
                                  "descriptor_offset": pose["descriptor_offset"],
                                  "labels": {"0": "shield"}}
                                 for pose in inventory["poses"]]}
        output = profile_from_part_assignments(
            catalog, poses, [(inventory, assignments)],
            {("knight", "shield", 3): 0x03E0})
        self.assertEqual(output[:8], b"MQ3MCL02")
        cursor = 40
        for form in FORMS:
            count = struct.unpack_from("<H", output, cursor)[0]
            cursor += 2 + count * 8 + 34
            rules = struct.unpack_from("<H", output, cursor)[0]
            self.assertEqual(rules, 2 if form == "knight" else 0)
            cursor += 2 + rules * 18
        incomplete = deepcopy(assignments)
        incomplete["poses"][1]["labels"].clear()
        with self.assertRaisesRegex(ValueError, "unmapped"):
            profile_from_part_assignments(
                catalog, poses, [(inventory, incomplete)],
                {("knight", "shield", 3): 0x03E0})

    def test_uniform_part_color_flattens_shades_without_touching_other_part(self):
        catalog = {"format": 1, "character": "Mickey", "tile_count": 64,
                   "rom_sha256": "aa" * 32,
                   "forms": {form: {"unique_tile_hashes": ["0000000000000001",
                                                               "0000000000000002"]}
                             for form in FORMS}}
        poses = {"rom_sha256": "aa" * 32,
                 "forms": [{"type": 3, "label": "mickey_knight",
                            "animations": [{"number": 0, "poses": [
                                {"graphic_pair": 4, "descriptor_offset": 40},
                                {"graphic_pair": 5, "descriptor_offset": 50}]}]}]}
        inventory = {"format": 1, "rom_sha256": "aa" * 32,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": 0, "frame": 0, "graphic_pair": 4,
                          "descriptor_offset": 40, "status": "rendered",
                          "components": [
                              {"id": 0, "palette_index": 4, "area": 1,
                               "source_keys": [["0000000000000010", 1, False]]},
                              {"id": 1, "palette_index": 4, "area": 1,
                               "source_keys": [["0000000000000030", 3, False]]}]},
                         {"animation": 0, "frame": 1, "graphic_pair": 5,
                          "descriptor_offset": 50, "status": "rendered",
                          "components": [
                              {"id": 0, "palette_index": 5, "area": 1,
                               "source_keys": [["0000000000000020", 2, False]]}]}]}
        assignments = {"format": 1, "rom_sha256": "aa" * 32,
                       "type": 3, "form": "mickey_knight",
                       "parts": ["plume", "body"],
                       "poses": [{"animation": 0, "frame": 0,
                                  "graphic_pair": 4, "descriptor_offset": 40,
                                  "labels": {"0": "plume", "1": "body"}},
                                 {"animation": 0, "frame": 1,
                                  "graphic_pair": 5, "descriptor_offset": 50,
                                  "labels": {"0": "plume"}}]}
        output = profile_from_part_assignments(
            catalog, poses, [(inventory, assignments)],
            {("knight", "plume"): 0x03E0})
        cursor = 40
        for form in FORMS:
            count = struct.unpack_from("<H", output, cursor)[0]
            cursor += 2 + count * 8 + 34
            rule_count = struct.unpack_from("<H", output, cursor)[0]
            cursor += 2
            if form == "knight":
                self.assertEqual(rule_count, 2)
                self.assertEqual(
                    [struct.unpack_from("<QQH", output, cursor + index * 18)
                     for index in range(rule_count)],
                    [(0x10, 1 << 1, 0x03E0), (0x20, 1 << 2, 0x03E0)])
            else:
                self.assertEqual(rule_count, 0)
            cursor += rule_count * 18
        self.assertEqual(cursor, len(output))
        incomplete = deepcopy(assignments)
        incomplete["poses"][1]["labels"].clear()
        with self.assertRaisesRegex(ValueError, "unmapped"):
            profile_from_part_assignments(
                catalog, poses, [(inventory, incomplete)],
                {("knight", "plume"): 0x03E0})
        with self.assertRaisesRegex(ValueError, "conflict"):
            profile_from_part_assignments(
                catalog, poses, [(inventory, assignments)],
                {("knight", "plume"): 0x03E0,
                 ("knight", "plume", 3): 0x7C00})


if __name__ == "__main__":
    unittest.main()
