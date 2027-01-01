"""Synthetic source-pixel sector graph cases."""

import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_sectors import (atomic_components, learn_neighbor_cues,
                                   match_component_by_cues, palette_components,
                                   palette_union_components,
                                   propagate_sector_keys, survey_sector)


class CharacterSectorTests(unittest.TestCase):
    def test_reviewed_sector_can_span_disconnected_components(self):
        palette = [1, 0, 1, 0, 1]
        first = (palette, ["cape-top", None, "cape-bottom", None, "glove"])
        second = (palette, ["cape-top-2", None, "cape-bottom-2", None,
                            "glove-2"])
        report = survey_sector([first, second], 5, 1, palette, 0, 0,
                               expected_poses=2, palette_indices={1},
                               manual={0: ((0, 0), (2, 0)),
                                       1: ((0, 0), (2, 0))},
                               reviewed_only=True)
        self.assertTrue(report.complete)
        self.assertEqual(report.selected_by_pose[0],
                         {"cape-top", "cape-bottom"})
        self.assertEqual(report.selected_by_pose[1],
                         {"cape-top-2", "cape-bottom-2"})
        with self.assertRaisesRegex(ValueError, "same component"):
            survey_sector([first], 5, 1, palette, 0, 0,
                          expected_poses=1, palette_indices={1},
                          manual={0: ((0, 0), (0, 0))})
        reused = (palette, ["cape-top", None, "cape-bottom", None,
                            "cape-top"])
        collision = survey_sector([reused], 5, 1, palette, 0, 0,
                                  expected_poses=1, palette_indices={1},
                                  manual={0: ((0, 0), (2, 0))},
                                  reviewed_only=True)
        self.assertFalse(collision.complete)
        self.assertEqual(collision.conflicting_keys, {"cape-top"})

    def test_atomic_components_keep_touching_objects_separate(self):
        components = atomic_components(
            [1, 1, 0, 1, 1, 0, 1, 0, 0, 1],
            [0, 0, None, 1, 1, None, 0, None, None, 2], 5, 2)
        self.assertEqual([(part.palette_index, part.object_slot,
                           len(part.pixels)) for part in components],
                         [(1, 0, 3), (1, 1, 2), (1, 2, 1)])

    def test_propagates_components_without_crossing_sectors(self):
        assigned, ambiguous, unmapped = propagate_sector_keys(
            [{"shield_seed", "shield_new"}, {"feather_seed", "feather_new"},
             {"unknown_a", "unknown_b"}],
            {"shield": {"shield_seed"}, "feather": {"feather_seed"}})
        self.assertEqual(assigned["shield"], {"shield_seed", "shield_new"})
        self.assertEqual(assigned["feather"], {"feather_seed", "feather_new"})
        self.assertEqual(ambiguous, set())
        self.assertEqual(unmapped, {"unknown_a", "unknown_b"})

    def test_conflicting_component_fails_closed(self):
        assigned, ambiguous, unmapped = propagate_sector_keys(
            [{"shield_seed", "intermediate"},
             {"intermediate", "feather_seed", "new"}],
            {"shield": {"shield_seed"}, "feather": {"feather_seed"}})
        self.assertEqual(assigned, {"shield": set(), "feather": set()})
        self.assertEqual(ambiguous,
                         {"shield_seed", "feather_seed", "intermediate", "new"})
        self.assertEqual(unmapped, set())

    def test_duplicate_key_in_seed_groups_is_ambiguous(self):
        assigned, ambiguous, _ = propagate_sector_keys(
            [{"shared", "neighbor"}],
            {"shield": {"shared"}, "feather": {"shared"}})
        self.assertEqual(assigned, {"shield": set(), "feather": set()})
        self.assertEqual(ambiguous, {"shared", "neighbor"})

    def test_neighbor_cues_track_one_region_of_shared_color(self):
        width, height = 25, 7

        def scene(left: int, duplicate_cue: bool = False) -> list[int]:
            palette = [0] * (width * height)
            for y in range(1, 5):
                for x in (left, left + 1, 18, 19):
                    palette[y * width + x] = 1
                palette[y * width + left + 2] = 2
                palette[y * width + 20] = 2 if duplicate_cue else 3
            return palette

        idle = scene(1)
        idle_parts = palette_components(idle, width, height, 1)
        seed = next(part for part in idle_parts if (1, 1) in part)
        cues = learn_neighbor_cues(idle, width, height, seed,
                                   (part for part in idle_parts if part is not seed),
                                   selected_index=1)
        self.assertEqual(cues[0][2], 2)
        moved = scene(4)
        moved_parts = palette_components(moved, width, height, 1)
        self.assertIn((4, 1), match_component_by_cues(
            moved, width, height, moved_parts, cues, min_score=1, min_margin=1))
        ambiguous = scene(4, duplicate_cue=True)
        self.assertIsNone(match_component_by_cues(
            ambiguous, width, height, palette_components(ambiguous, width, height, 1),
            cues, min_score=1, min_margin=1))

        def sources(palette: list[int]) -> list[tuple[int, int] | None]:
            return [(x, y) if palette[y * width + x] else None
                    for y in range(height) for x in range(width)]

        idle_sources, moved_sources = sources(idle), sources(moved)
        observations = [(idle, idle_sources), (moved, moved_sources)]
        complete = survey_sector(observations, width, height, idle, 1, 1,
                                 expected_poses=2, min_score=1, min_margin=1)
        self.assertTrue(complete.complete)
        self.assertIn((4, 1), complete.selected_keys)
        incomplete = survey_sector(observations, width, height, idle, 1, 1,
                                   expected_poses=3, min_score=1, min_margin=1)
        self.assertFalse(incomplete.complete)
        self.assertEqual(incomplete.missing_poses, 1)
        moved_sources[1 * width + 18] = (1, 1)
        conflicting = survey_sector(observations, width, height, idle, 1, 1,
                                    expected_poses=2, min_score=1, min_margin=1)
        self.assertFalse(conflicting.complete)
        self.assertEqual(conflicting.conflicting_keys, {(1, 1)})

    def test_idle_section_is_retained_without_transfer_cues(self):
        palette = [1, 0, 0, 1]
        report = survey_sector([(palette, ["selected", None, None, "other"])],
                               4, 1, palette, 0, 0, expected_poses=1)
        self.assertEqual(report.classified_poses, 1)
        self.assertEqual(report.selected_keys, {"selected"})
        self.assertFalse(report.complete)
        reviewed = survey_sector([(palette, ["selected", None, None, "other"])],
                                 4, 1, palette, 0, 0, expected_poses=1,
                                 manual={0: (0, 0)}, palette_indices={1},
                                 reviewed_only=True)
        self.assertTrue(reviewed.complete)

    def test_reviewed_pose_can_select_or_mark_absent_with_collision_audit(self):
        palette = [1, 2, 0, 1, 3]
        first = (palette, ["shield", "trim", None, "plume", "other"])
        second = (palette, ["left", "trim2", None, "reviewed", "other2"])
        report = survey_sector([first, second], 5, 1, palette, 0, 0,
                               expected_poses=2, manual={1: (3, 0)})
        self.assertEqual(report.selected_by_pose[1], {"reviewed"})
        self.assertEqual(report.classified_poses, 2)
        third = (palette, ["shield", "trim3", None, "third", "other3"])
        audited = survey_sector([first, second, third], 5, 1, palette, 0, 0,
                                expected_poses=3,
                                manual={1: (3, 0), 2: None})
        self.assertEqual(audited.absent_poses, 1)
        self.assertIn("shield", audited.conflicting_keys)
        with self.assertRaisesRegex(ValueError, "misses the target color"):
            survey_sector([first, second], 5, 1, palette, 0, 0,
                          expected_poses=2, manual={1: (2, 0)})

    def test_multi_shade_section_keeps_distant_shared_colors_separate(self):
        palette = [5, 2, 0, 0, 0, 0, 2, 6,
                   0, 0, 3, 0, 0, 0, 3, 0]
        groups = palette_union_components(palette, 8, 2, {2, 3})
        self.assertEqual({frozenset(group) for group in groups},
                         {frozenset({(1, 0), (2, 1)}),
                          frozenset({(6, 0), (6, 1)})})
        first_sources = [f"first-{x}" if index in {2, 3} else None
                         for x, index in enumerate(palette)]
        second_sources = [f"second-{x}" if index in {2, 3} else None
                          for x, index in enumerate(palette)]
        report = survey_sector([(palette, first_sources),
                                (palette, second_sources)],
                               8, 2, palette, 1, 0, expected_poses=2,
                               manual={1: (6, 0)}, palette_indices={2, 3})
        self.assertEqual(report.selected_by_pose[0], {"first-1", "first-10"})
        self.assertEqual(report.selected_by_pose[1], {"second-6", "second-14"})
        self.assertEqual(report.conflicting_keys, set())
        proposal = survey_sector([(palette, first_sources),
                                  (palette, second_sources)],
                                 8, 2, palette, 1, 0, expected_poses=2,
                                 manual={1: (6, 0)}, palette_indices={2, 3},
                                 reviewed_only=True)
        self.assertFalse(proposal.complete)
        self.assertEqual(proposal.unreviewed_poses, 1)
        reviewed = survey_sector([(palette, first_sources),
                                  (palette, second_sources)],
                                 8, 2, palette, 1, 0, expected_poses=2,
                                 manual={0: (1, 0), 1: (6, 0)},
                                 palette_indices={2, 3}, reviewed_only=True)
        self.assertEqual(reviewed.unreviewed_poses, 0)
        self.assertTrue(reviewed.complete)
        with self.assertRaisesRegex(ValueError, "must contain the idle seed"):
            survey_sector([(palette, first_sources)], 8, 2, palette, 1, 0,
                          expected_poses=1, palette_indices={3})


if __name__ == "__main__":
    unittest.main()
