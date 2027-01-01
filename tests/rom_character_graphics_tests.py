"""Synthetic OBJ VRAM retention cases."""

import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_graphics import (animation_dependencies, descriptor_tiles,
                                    loaded_tiles, copy_pair,
                                    preceding_frame_state_groups,
                                    retained_state_space,
                                    preceding_animation_variants)


class CharacterGraphicsTests(unittest.TestCase):
    def make_case(self):
        bank = {"bank_offset": 100, "boundaries": [0, 64, 128, 160, 192],
                "graphic_pairs": 2}
        rom = bytearray(512)
        rom[300:306] = bytes((1, 0x81, 0, 0, 0, 0))
        return bytes(rom), bank

    def test_2d_object_uses_both_rows_of_tiles(self):
        rom, bank = self.make_case()
        self.assertEqual(descriptor_tiles(rom, 300), {0, 1, 32, 33})
        self.assertEqual(loaded_tiles(bank, 0), {0, 1, 32, 33})
        self.assertEqual(loaded_tiles(bank, 1), {0, 32})

    def test_distinguishes_previous_frame_from_previous_animation(self):
        rom, bank = self.make_case()
        animation = {"poses": [{"graphic_pair": 0, "descriptor_offset": 300},
                               {"graphic_pair": 1, "descriptor_offset": 300}]}
        report = animation_dependencies(rom, bank, animation)
        self.assertEqual(report[0]["carried_from_prior_frame"], [])
        self.assertEqual(report[1]["carried_from_prior_frame"], [1, 33])
        self.assertEqual(report[1]["requires_prior_animation"], [])
        initial = animation_dependencies(rom, bank, {"poses": [animation["poses"][1]]})
        self.assertEqual(initial[0]["requires_prior_animation"], [1, 33])

    def test_partial_copy_keeps_tiles_from_previous_pair(self):
        rom, bank = self.make_case()
        source = bytearray(rom)
        source[104:168] = bytes([1] * 64)
        source[168:232] = bytes([2] * 64)
        source[232:264] = bytes([3] * 32)
        source[264:296] = bytes([4] * 32)
        vram = bytearray(0x800)
        copy_pair(bytes(source), bank, 0, vram)
        copy_pair(bytes(source), bank, 1, vram)
        self.assertEqual(vram[0], 3)
        self.assertEqual(vram[32], 1)
        self.assertEqual(vram[0x400], 4)
        self.assertEqual(vram[0x420], 2)

    def test_rejects_unaligned_or_missing_pair(self):
        _, bank = self.make_case()
        with self.assertRaisesRegex(ValueError, "outside bank"):
            loaded_tiles(bank, 2)
        bad = dict(bank, boundaries=[0, 63, 128, 160, 192])
        with self.assertRaisesRegex(ValueError, "invalid graphics pair"):
            loaded_tiles(bad, 0)

    def test_preceding_animation_variants_excludes_incomplete_history(self):
        rom, bank = self.make_case()
        source = bytearray(rom)
        source[104:168] = bytes([1] * 64)
        source[168:232] = bytes([2] * 64)
        current = {"poses": [{"graphic_pair": 1, "descriptor_offset": 300}]}
        complete = {"poses": [{"graphic_pair": 0, "descriptor_offset": 300}]}
        form = {"animations": [current, complete]}
        self.assertEqual(preceding_animation_variants(bytes(source), bank, form, current),
                         {"required_tiles": 2, "complete_predecessors": 1,
                          "incomplete_predecessors": 1,
                          "distinct_complete_states": 1})
        self.assertEqual(preceding_animation_variants(bytes(source), bank, form, complete)
                         ["required_tiles"], 0)

    def test_preceding_frame_groups_equal_retained_states_and_flags_unknown(self):
        rom, bank = self.make_case()
        source = bytearray(rom)
        source[104:168] = bytes([1] * 64)
        source[168:232] = bytes([2] * 64)
        source[232:264] = bytes([3] * 32)
        source[264:296] = bytes([4] * 32)
        current = {"number": 0, "poses": [
            {"graphic_pair": 1, "descriptor_offset": 300}]}
        complete = {"number": 1, "poses": [
            {"graphic_pair": 0, "descriptor_offset": 300}]}
        partial_after_complete = {"number": 2, "poses": [
            {"graphic_pair": 0, "descriptor_offset": 300},
            {"graphic_pair": 1, "descriptor_offset": 300}]}
        form = {"animations": [current, complete, partial_after_complete]}
        grouped = preceding_frame_state_groups(bytes(source), bank, form,
                                               current, 0)
        self.assertEqual(grouped["required_tiles"], [1, 33])
        self.assertEqual(grouped["incomplete_predecessors"], [0])
        self.assertEqual(len(grouped["complete_groups"]), 1)
        self.assertEqual(grouped["complete_groups"][0]["predecessors"], [1, 2])
        with self.assertRaisesRegex(ValueError, "outside animation"):
            preceding_frame_state_groups(bytes(source), bank, form, current, 1)

    def test_state_space_combines_tiles_from_multiple_prior_scripts(self):
        bank = {"bank_offset": 100, "boundaries": [0, 64, 96, 128, 192],
                "graphic_pairs": 2}
        rom = bytearray(512)
        rom[136:168] = bytes([2] * 32)   # pair 0 writes tile 1
        rom[264:296] = bytes([4] * 32)   # pair 1 writes tile 33
        form = {"animations": [
            {"poses": [{"graphic_pair": 0}]},
            {"poses": [{"graphic_pair": 1}]}]}
        space = retained_state_space(bytes(rom), bank, form, [1, 33])
        self.assertFalse(space.truncated)
        self.assertEqual(len(space.states), 4)
        self.assertEqual(space.complete, {(bytes([2] * 32), bytes([4] * 32))})
        capped = retained_state_space(bytes(rom), bank, form, [1, 33], 2)
        self.assertTrue(capped.truncated)
        with self.assertRaisesRegex(ValueError, "invalid"):
            retained_state_space(bytes(rom), bank, form, [1, 1])


if __name__ == "__main__":
    unittest.main()
