"""Synthetic source-key checks for private idle section export."""

from __future__ import annotations

import unittest

from rom_character_section_export import build_section_entry


class SectionExportTests(unittest.TestCase):
    def test_same_palette_color_keeps_two_source_sections(self):
        sources = [None] * (240 * 160)
        palette = [0] * len(sources)
        sources[0], sources[1] = (42, 0, False), (42, 1, False)
        palette[0] = palette[1] = 3
        shield = {"idle": {"x": 0, "y": 0},
                  "poses": [{"source_keys": [["000000000000002a", 0, False]]}]}
        plume = {"idle": {"x": 1, "y": 0},
                 "poses": [{"source_keys": [["000000000000002a", 1, False]]}]}
        first = build_section_entry(shield, sources, palette, (0, 0, 2, 1), "Shield")
        second = build_section_entry(plume, sources, palette, (0, 0, 2, 1), "Plume")
        self.assertEqual(first["preview_palette_indices"], [2])
        self.assertEqual(second["preview_palette_indices"], [2])
        self.assertEqual(first["preview_pixels"], [0])
        self.assertEqual(second["preview_pixels"], [1])
        self.assertEqual(first["rules"][0]["pixel_mask"], "0000000000000001")
        self.assertEqual(second["rules"][0]["pixel_mask"], "0000000000000002")

    def test_missing_idle_seed_is_rejected(self):
        sources = [None] * (240 * 160)
        survey = {"idle": {"x": 0, "y": 0},
                  "poses": [{"source_keys": [["000000000000002a", 0, False]]}]}
        with self.assertRaisesRegex(ValueError, "idle seed"):
            build_section_entry(survey, sources, [0] * len(sources),
                                (0, 0, 1, 1), "Missing")


if __name__ == "__main__":
    unittest.main()
