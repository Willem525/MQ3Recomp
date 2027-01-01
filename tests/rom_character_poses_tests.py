"""Synthetic animation table cases; no game data is stored here."""

import hashlib
import struct
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_poses import (boundary_addresses, parse_animation, rom_pointer,
                                 parse_descriptor, scan_forms)


class CharacterPoseTests(unittest.TestCase):
    def make_rom(self):
        rom = bytearray(1024)
        base = 200
        graphics_index_offset = 300
        struct.pack_into("<I", rom, 64, 0x08000000 + 500)
        struct.pack_into("<I", rom, 100, 0x08000000 + 400)
        struct.pack_into("<III", rom, 400, 0x08000000 + 600,
                         0x08000000 + 620, 0x08000000 + 630)
        struct.pack_into("<I", rom, 412, 0x08000000 + 650)
        rom[600] = 3
        struct.pack_into("<II", rom, 601, 700 - base,
                         graphics_index_offset - base)
        rom[609] = 0xFD
        rom[620] = 0xFE  # Empty script is a valid animation slot.
        rom[630] = 4
        struct.pack_into("<II", rom, 631, 710 - base,
                         graphics_index_offset + 4 - base)
        rom[639] = 0xFE
        rom[650] = 1
        struct.pack_into("<II", rom, 651, 720 - base, 999 - base)
        rom[659] = 0xFD
        for offset in (700, 710, 720):
            rom[offset:offset + 6] = bytes((1, 0x81, 0, 0, 0, 0))
        index = {"rom_sha256": hashlib.sha256(rom).hexdigest(),
                 "entries": [{"bank_offset": 500, "label": "synthetic",
                              "frame_index_offset": graphics_index_offset,
                              "boundaries": [0, 32, 64, 96, 128]}]}
        return bytes(rom), index

    def test_scans_full_table_and_stops_at_unrelated_data(self):
        rom, index = self.make_rom()
        result = scan_forms(rom, index, 100, 64, 200, 0, 1)
        self.assertEqual(len(result), 1)
        form = result[0]
        self.assertEqual(len(form["animations"]), 3)
        self.assertEqual([len(a["poses"]) for a in form["animations"]], [1, 0, 1])
        self.assertEqual([a["poses"][0]["graphic_pair"] for a in form["animations"] if a["poses"]],
                         [0, 1])
        self.assertEqual(form["unreferenced_nonempty_pairs"], [])
        self.assertEqual(len(form["descriptors"]), 2)

    def test_rejects_wrong_rom_and_invalid_frame_reference(self):
        rom, index = self.make_rom()
        with self.assertRaisesRegex(ValueError, "different ROM"):
            scan_forms(rom + b"x", index, 100, 64, 200, 0, 1)
        with self.assertRaisesRegex(ValueError, "not a bank pair"):
            parse_animation(rom, 650, 200, boundary_addresses(index["entries"][0]))
        with self.assertRaisesRegex(ValueError, "not a ROM pointer"):
            rom_pointer(rom, 0)

    def test_reports_missing_pair_instead_of_assuming_reachability(self):
        rom, index = self.make_rom()
        changed = bytearray(rom)
        struct.pack_into("<I", changed, 408, 0x08000000 + 650)
        index["rom_sha256"] = hashlib.sha256(changed).hexdigest()
        form = scan_forms(bytes(changed), index, 100, 64, 200, 0, 1)[0]
        self.assertEqual(form["unreferenced_nonempty_pairs"], [1])

    def test_rejects_bad_boundaries_and_unterminated_script(self):
        rom, index = self.make_rom()
        entry = dict(index["entries"][0], boundaries=[0, 32, 16, 96, 128])
        with self.assertRaisesRegex(ValueError, "invalid graphics boundaries"):
            boundary_addresses(entry)
        endless = bytearray(32 + 9 * 256)
        endless[0:6] = bytes((1, 1, 0, 0, 0, 0))
        with self.assertRaisesRegex(ValueError, "frame limit"):
            parse_animation(endless, 32, 0, {0: 0})

    def test_descriptor_groups_have_separate_layout_flags(self):
        rom = bytes((2, 0x82, 1, 2, 3, 4, 5, 6, 7, 8,
                     0x01, 9, 10, 11, 12))
        groups = parse_descriptor(rom, 0)
        self.assertEqual([(g.alternate_layout, g.object_offsets) for g in groups],
                         [(True, (2, 6)), (False, (11,))])
        with self.assertRaisesRegex(ValueError, "truncated OAM objects"):
            parse_descriptor(rom[:-1], 0)


if __name__ == "__main__":
    unittest.main()
