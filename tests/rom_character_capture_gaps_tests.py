"""Synthetic checks for captured OBJ sector gaps."""

import unittest

from rom_character_capture_gaps import adjacent_gaps


class CaptureGapTests(unittest.TestCase):
    def test_neighboring_shade_gap_excludes_unrelated_object(self):
        sources = ["seed", "gap", "other", None, None, None, None, "remote"]
        palette = [11, 9, 9, 0, 0, 0, 0, 9]
        objects = [3, 3, 4, None, None, None, None, 3]
        selected, gaps, unmatched = adjacent_gaps(
            sources, palette, objects, {3}, {"seed"}, {9, 11}, 4, 2)
        self.assertEqual((selected, gaps, unmatched), (1, {1}, 2))

    def test_diagonal_neighbor_is_reported(self):
        sources = ["seed", None, None, None, "gap", None, None, None, None]
        palette = [11, 0, 0, 0, 9, 0, 0, 0, 0]
        objects = [3, None, None, None, 3, None, None, None, None]
        self.assertEqual(adjacent_gaps(
            sources, palette, objects, {3}, {"seed"}, {9}, 3, 3),
            (1, {4}, 1))

    def test_rejects_invalid_maps(self):
        with self.assertRaisesRegex(ValueError, "invalid captured"):
            adjacent_gaps(["seed"], [], [3], {3}, {"seed"}, {9}, 1, 1)


if __name__ == "__main__":
    unittest.main()
