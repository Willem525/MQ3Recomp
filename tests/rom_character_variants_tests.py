"""Synthetic inherited-OBJ variant catalog checks."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_variants import analyze_dependent_pose


class CharacterVariantTests(unittest.TestCase):
    def test_complete_predecessor_is_rendered_without_guessing_missing_history(self):
        bank = {"bank_offset": 100, "boundaries": [0, 64, 128, 160, 192],
                "graphic_pairs": 2}
        rom = bytearray(512)
        rom[104:168] = bytes([0x11] * 64)
        rom[168:232] = bytes([0x22] * 64)
        rom[232:264] = bytes([0x33] * 32)
        rom[264:296] = bytes([0x44] * 32)
        rom[300:306] = bytes((1, 0x81, 0, 0, 0, 0))
        current = {"number": 0, "poses": [
            {"graphic_pair": 1, "descriptor_offset": 300}]}
        complete = {"number": 1, "poses": [
            {"graphic_pair": 0, "descriptor_offset": 300}]}
        form = {"animations": [current, complete]}
        result = analyze_dependent_pose(bytes(rom), bank, form, current, 0,
                                        bytes(1024))
        self.assertEqual(result["required_tiles"], [1, 33])
        self.assertEqual(result["incomplete_predecessors"], [0])
        self.assertFalse(result["arbitrary_history_overapproximation"]["truncated"])
        self.assertGreaterEqual(result["arbitrary_history_overapproximation"]
                                ["complete_states_seen"], 1)
        self.assertEqual(len(result["complete_groups"]), 1)
        group = result["complete_groups"][0]
        self.assertEqual(group["predecessors"], [1])
        self.assertEqual(len(group["visual_sha256"]), 64)
        self.assertEqual(len(group["visible_sources_sha256"]), 64)
        self.assertGreater(group["visible_pixels"], 0)
        self.assertEqual(group["unsupported_pixels"], 0)


if __name__ == "__main__":
    unittest.main()
