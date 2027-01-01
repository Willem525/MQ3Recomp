"""Synthetic regression tests for source-scoped shade expansion."""

from __future__ import annotations

import unittest

from rom_character_section_shades import (
    adjacent_shade_positions, expand_reviewed_section,
)


def observation(extra_reuse: bool = False):
    sources = [None] * (240 * 160)
    indices = [0] * len(sources)
    sources[0], sources[1] = (1, 0, False), (2, 0, False)
    indices[0], indices[1] = 11, 9
    if extra_reuse:
        sources[3], indices[3] = (2, 0, False), 9
    return sources, indices


def survey():
    pose = {"status": "selected", "source_keys": [["0000000000000001", 0, False]]}
    return {"coverage": {"complete": True}, "poses": [pose.copy(), pose.copy()],
            "palette_indices": [11]}


class ShadeExpansionTests(unittest.TestCase):
    def test_adjacent_shadow_extends_one_section_in_both_poses(self):
        observations = [observation(), observation()]
        extended, keys = expand_reviewed_section(survey(), observations, {9})
        self.assertEqual(keys, {(2, 0, False)})
        self.assertEqual(extended["palette_indices"], [9, 11])
        self.assertTrue(all(len(pose["source_keys"]) == 2
                            for pose in extended["poses"]))
        self.assertEqual(extended["shade_extension"]["visible_pixels"], 2)

    def test_reused_source_pixel_outside_region_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "reused outside"):
            expand_reviewed_section(survey(),
                                    [observation(), observation(extra_reuse=True)], {9})

    def test_nonadjacent_color_is_not_selected(self):
        sources, indices = observation(extra_reuse=True)
        self.assertEqual(adjacent_shade_positions(
            sources, indices, {(1, 0, False)}, {9}, 240, 160), {1})


if __name__ == "__main__":
    unittest.main()
