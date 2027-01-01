"""Synthetic checks for private animation selector inventories."""

import hashlib
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_selector import selector_inventory


def sample():
    rom = bytearray(128)
    rom[0x18:0x1c] = (0x08000040).to_bytes(4, "little")
    rom[0x1c:0x20] = (0x08000044).to_bytes(4, "little")
    rom[0x40:0x44] = bytes((0, 2, 4, 0))
    rom[0x44:0x48] = bytes((0, 2, 0, 2))
    sha = hashlib.sha256(rom).hexdigest()
    catalog = {"rom_sha256": sha, "forms": [
        {"type": 2, "animations": [{"number": i} for i in range(4)]},
        {"type": 3, "animations": [{"number": i} for i in range(2)]}]}
    variants = {"rom_sha256": sha, "forms": [
        {"type": 2, "dependent_poses": [{"animation": 2}, {"animation": 3}]},
        {"type": 3, "dependent_poses": [{"animation": 1}]}]}
    return bytes(rom), catalog, variants


class SelectorInventoryTests(unittest.TestCase):
    def test_reports_possible_outputs_without_claiming_reachability(self):
        rom, catalog, variants = sample()
        result = selector_inventory(rom, catalog, variants, 0x10)
        self.assertEqual(result["table_size"], 4)
        self.assertEqual(result["forms"][0]["candidate_animations"], [0, 1, 2])
        self.assertEqual(result["forms"][0]["slot_values"], [0, 2, 4, 0])
        self.assertEqual(result["forms"][0]["dependent_present"], [2])
        self.assertEqual(result["forms"][0]["dependent_absent"], [3])
        self.assertEqual(result["forms"][0]["dependent_selector_slots"],
                         {"2": [2]})
        self.assertEqual(result["forms"][1]["dependent_present"], [1])
        self.assertEqual(result["forms"][1]["dependent_selector_slots"],
                         {"1": [1, 3]})

    def test_rejects_wrong_hash_and_invalid_animation_value(self):
        rom, catalog, variants = sample()
        with self.assertRaisesRegex(ValueError, "ROM hash"):
            selector_inventory(rom + b"\0", catalog, variants, 0x10)
        changed = bytearray(rom)
        changed[0x40] = 9
        sha = hashlib.sha256(changed).hexdigest()
        catalog["rom_sha256"] = variants["rom_sha256"] = sha
        with self.assertRaisesRegex(ValueError, "invalid selector"):
            selector_inventory(bytes(changed), catalog, variants, 0x10)


if __name__ == "__main__":
    unittest.main()
