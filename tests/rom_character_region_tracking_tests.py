"""Synthetic multi-shade sector tracking without any game artwork."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_region_tracking import (Region, RegionFeatures,
                                           connected_matches,
                                           extract_regions, match_regions,
                                           minimum_assignment, reference_regions,
                                           suggest_shades_from_palette)


class RegionTrackingTests(unittest.TestCase):
    def test_actor_anchor_ignores_detached_effect_for_relative_position(self):
        palette = [0, 1, 2, 0, 0, 3]
        plain = extract_regions(palette, 6, 1, {2})[0]
        anchored = extract_regions(palette, 6, 1, {2}, {1})[0]
        self.assertEqual(plain.features.position, (0.2, 0.0))
        self.assertEqual(anchored.features.position, (1.0, 0.0))
        self.assertEqual(extract_regions(palette, 6, 1, {2}, {4})[0].features,
                         plain.features)
        with self.assertRaisesRegex(ValueError, "anchor shades"):
            extract_regions(palette, 6, 1, {2}, {0})

    def test_directional_border_distinguishes_sides_with_same_neighbors(self):
        left = extract_regions([1, 2, 0], 3, 1, {2})[0].features
        right = extract_regions([0, 2, 1], 3, 1, {2})[0].features
        self.assertEqual(left.border, right.border)
        self.assertNotEqual(left.directional_border, right.directional_border)

    def test_adjacent_palette_shades_are_suggested_without_crossing_hue_family(self):
        palette = bytearray(1024)
        def put(index, red, green, blue):
            color = red | green << 5 | blue << 10
            palette[512 + (index - 1) * 2:514 + (index - 1) * 2] = color.to_bytes(2, 'little')
        for entry in ((2, 15, 0, 5), (3, 20, 0, 0), (4, 31, 0, 0),
                      (5, 8, 8, 18), (9, 15, 11, 7), (10, 25, 17, 0),
                      (11, 31, 26, 0), (12, 25, 25, 25)):
            put(*entry)
        self.assertEqual(suggest_shades_from_palette(bytes(palette), 4), {2, 3, 4})
        self.assertEqual(suggest_shades_from_palette(bytes(palette), 11), {10, 11})
        with self.assertRaisesRegex(ValueError, 'bank-zero'):
            suggest_shades_from_palette(bytes(palette), 17)

    def test_minimum_assignment_avoids_greedy_collision(self):
        self.assertEqual(minimum_assignment([[1.0, 2.0], [1.0, 100.0]]),
                         [1, 0])
        self.assertEqual(minimum_assignment([[4.0, 1.0, 3.0],
                                             [2.0, 0.0, 5.0],
                                             [3.0, 2.0, 2.0]]), [1, 0, 2])
        with self.assertRaisesRegex(ValueError, "enough columns"):
            minimum_assignment([[1.0], [2.0]])

    def test_two_shared_color_regions_remain_independent_after_shading(self):
        width, height = 12, 8
        reference = [0] * (width * height)
        target = [0] * (width * height)
        for x, y, color in ((1, 1, 2), (2, 1, 3), (1, 2, 3),
                            (8, 4, 2), (9, 4, 3), (8, 5, 2)):
            reference[y * width + x] = color
        for x, y, color in ((2, 1, 3), (3, 1, 3), (2, 2, 3),
                            (7, 4, 2), (8, 4, 2), (7, 5, 3)):
            target[y * width + x] = color
        seeds = reference_regions(extract_regions(reference, width, height, {2, 3}),
                                  {"crest": (1, 1), "panel": (8, 4)})
        candidates = extract_regions(target, width, height, {2, 3})
        assigned = match_regions(seeds, candidates)
        self.assertIn((2, 1), candidates[assigned["crest"]].pixels)
        self.assertIn((7, 4), candidates[assigned["panel"]].pixels)
        self.assertNotEqual(assigned["crest"], assigned["panel"])

    def test_missing_region_is_not_replaced_by_a_second_name(self):
        reference = [2, 0, 0, 3]
        seeds = reference_regions(extract_regions(reference, 4, 1, {2, 3}),
                                  {"left": (0, 0), "right": (3, 0)})
        candidates = extract_regions([2, 0, 0, 0], 4, 1, {2, 3})
        assigned = match_regions(seeds, candidates)
        self.assertEqual(assigned, {"left": 0, "right": None})
        with self.assertRaisesRegex(ValueError, "unique candidate"):
            reference_regions(extract_regions(reference, 4, 1, {2, 3}),
                              {"one": (0, 0), "same": (0, 0)})

    def test_reviewed_anchor_fixes_one_region_and_keeps_other_distinct(self):
        palette = [2, 0, 2, 0, 2]
        candidates = extract_regions(palette, 5, 1, {2})
        references = reference_regions(candidates,
                                       {"left": (0, 0), "middle": (2, 0)})
        assigned = match_regions(references, candidates, {"left": 2})
        self.assertEqual(assigned["left"], 2)
        self.assertNotEqual(assigned["middle"], 2)
        with self.assertRaisesRegex(ValueError, "reviewed region anchors"):
            match_regions(references, candidates, {"left": 2, "middle": 2})

    def test_pose_graph_flags_unrelated_region_without_calling_it_absent(self):
        def region(x):
            return Region(frozenset(), RegionFeatures(
                (x, 0.5), (0.1, 0.1), 0.1, (1.0,), (1.0,),
                (1.0,) + (0.0,) * 15))
        matches = {"reference": region(0.0), "bridge": region(0.1),
                   "similar": region(0.2), "unrelated": region(0.8)}
        self.assertEqual(connected_matches(matches, "reference", 0.35),
                         {"reference", "bridge", "similar"})
        with self.assertRaisesRegex(ValueError, "positive finite"):
            connected_matches(matches, "reference", 0.0)


if __name__ == "__main__":
    unittest.main()
