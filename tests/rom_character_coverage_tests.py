"""Synthetic coverage metrics for incomplete character masks."""

from __future__ import annotations

import unittest

from rom_character_coverage import coverage_counts


class CoverageTests(unittest.TestCase):
    def test_counts_visible_covered_and_uncovered_pixels(self):
        first = (1, 0, False)
        second = (2, 1, False)
        observations = [([first, second, None], [3, 7, 0]),
                        ([first, None, None], [3, 0, 0])]
        survey = {"poses": [
            {"source_keys": [["0000000000000001", 0, False]]},
            {"source_keys": [["0000000000000001", 0, False]]},
        ]}
        report = coverage_counts(observations, [survey])
        self.assertEqual(report["visible_pixels"], 3)
        self.assertEqual(report["covered_pixels"], 2)
        self.assertEqual(report["fully_covered_poses"], 1)
        self.assertEqual(report["uncovered_by_raw_palette_index"], {"6": 1})

    def test_rejects_two_sections_owning_one_source_pixel(self):
        observation = [([(1, 0, False)], [3])]
        section = {"poses": [{"source_keys": [["0000000000000001", 0, False]]}]}
        with self.assertRaisesRegex(ValueError, "overlap"):
            coverage_counts(observation, [section, section])


if __name__ == "__main__":
    unittest.main()
