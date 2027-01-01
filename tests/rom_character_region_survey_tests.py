"""Synthetic proposal and provenance checks for generic region surveys."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_region_survey import (parse_negative_annotations,
                                         parse_positive_annotations,
                                         propose_regions)


class RegionSurveyTests(unittest.TestCase):
    def test_missing_actor_anchor_is_flagged_without_claiming_verification(self):
        records = [((0, 0), [1, 2], [(0, 0, False), (1, 0, False)]),
                   ((1, 0), [0, 2], [None, (2, 0, False)])]
        report = propose_regions(records, 2, 1, {2}, (0, 0),
                                 {"part": (1, 0)}, anchor_shades={1})
        self.assertEqual(report["coverage"]["actor_anchor_missing_poses"], 1)
        self.assertIn("actor_anchor_missing",
                      report["poses"][1]["regions"]["part"]["review_reasons"])
        with self.assertRaisesRegex(ValueError, "reference pose has no actor anchor"):
            propose_regions(records, 2, 1, {2}, (0, 0),
                            {"part": (1, 0)}, anchor_shades={3})

    def test_negative_annotations_match_rom_form_and_clicked_region(self):
        data = {"format": 1, "rom_sha256": "synthetic", "type": 4,
                "poses": [{"animation": 1, "frame": 0, "select": [2, 0],
                           "not_part": "cape"}]}
        parsed = parse_negative_annotations(data, "synthetic", 4)
        self.assertEqual(parsed, {(1, 0): [((2, 0), "cape")]})
        with self.assertRaisesRegex(ValueError, "ROM form"):
            parse_negative_annotations(data, "different", 4)
        with self.assertRaisesRegex(ValueError, "ROM form"):
            parse_negative_annotations([], "synthetic", 4)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            parse_negative_annotations({**data, "poses": data["poses"] * 2},
                                       "synthetic", 4)

    def test_positive_review_detects_wrong_assignment_without_changing_it(self):
        data = {"format": 1, "rom_sha256": "synthetic", "type": 4,
                "poses": [{"animation": 1, "frame": 0, "select": [2, 0],
                           "part": "glove"}]}
        parsed = parse_positive_annotations(data, "synthetic", 4)
        self.assertEqual(parsed, {(1, 0): [((2, 0), "glove")]})
        palette = [2, 0, 2]
        records = [((0, 0), palette, [(0, 0, False), None, (0, 2, False)]),
                   ((1, 0), palette, [(1, 0, False), None, (1, 2, False)])]
        report = propose_regions(records, 3, 1, {2}, (0, 0),
                                 {"glove": (0, 0)}, positive_annotations=parsed)
        self.assertEqual(report["poses"][1]["regions"]["glove"]["seed"], [0, 0])
        self.assertEqual(report["coverage"]["positive_review_regions"], 1)
        self.assertEqual(report["coverage"]["positive_exact_matches"], 0)
        self.assertEqual(report["coverage"]["positive_mismatches"],
                         [{"animation": 1, "frame": 0, "part": "glove",
                           "select": [2, 0]}])
        self.assertIn("reviewed_positive_mismatch",
                      report["poses"][1]["regions"]["glove"]["review_reasons"])
        constrained = propose_regions(records, 3, 1, {2}, (0, 0),
                                      {"glove": (0, 0)},
                                      positive_annotations=parsed,
                                      constrain_positives=True)
        self.assertEqual(constrained["poses"][1]["regions"]["glove"]["seed"],
                         [2, 0])
        self.assertTrue(constrained["poses"][1]["regions"]["glove"]["reviewed_anchor"])
        self.assertEqual(constrained["coverage"]["positive_exact_matches"], 1)
        self.assertEqual(constrained["coverage"]["positive_mismatches"], [])
        with self.assertRaisesRegex(ValueError, "misses a candidate"):
            propose_regions(records, 3, 1, {2}, (0, 0), {"glove": (0, 0)},
                            positive_annotations={(1, 0): [((1, 0), "glove")]})

    def test_negative_review_blocks_reuse_suggestion_and_flags_proposal(self):
        palette = [2, 0, 2]
        key = (7, 0, False)
        records = [((0, 0), palette, [key, None, (8, 0, False)]),
                   ((1, 0), palette, [(9, 0, False), None, key])]
        report = propose_regions(records, 3, 1, {2}, (0, 0),
                                 {"cape": (0, 0)},
                                 negative_annotations={(1, 0): [((2, 0), "cape")]})
        self.assertEqual(report["coverage"]["negative_review_regions"], 1)
        self.assertEqual(report["coverage"]["negative_conflicting_source_keys"], 1)
        self.assertEqual(report["coverage"]["negative_conflicting_proposals"],
                         {"cape": 1})
        self.assertIn("reviewed_negative_conflict",
                      report["poses"][0]["regions"]["cape"]["review_reasons"])
        candidate = next(item for item in report["coverage"]["reuse_review_priority"]
                         if item["animation"] == 1 and item["frame"] == 0)
        self.assertIsNone(candidate["suggested_part"])
        self.assertTrue(candidate["reviewed_negative_conflict"])
        with self.assertRaisesRegex(ValueError, "misses a candidate"):
            propose_regions(records, 3, 1, {2}, (0, 0), {"cape": (0, 0)},
                            negative_annotations={(1, 0): [((1, 0), "cape")]})

    def test_temporal_disagreement_flags_without_changing_proposal(self):
        def pose(frame, positions):
            palette = [0] * 10
            sources = [None] * 10
            palette[0] = palette[9] = 3  # stable actor bounds
            for x in positions:
                palette[x] = 2
                sources[x] = (frame, x, False)
            return (0, frame), palette, sources

        records = [pose(0, (1, 8)), pose(1, (4, 8)), pose(2, (2, 5))]
        static = propose_regions(records, 10, 1, {2}, (0, 0),
                                 {"moving": (1, 0)})
        audited = propose_regions(records, 10, 1, {2}, (0, 0),
                                  {"moving": (1, 0)}, temporal_audit=True)
        self.assertEqual(static["poses"][2]["regions"]["moving"]["seed"], [2, 0])
        self.assertEqual(audited["poses"][2]["regions"]["moving"]["seed"], [2, 0])
        self.assertIn("temporal_disagreement",
                      audited["poses"][2]["regions"]["moving"]["review_reasons"])
        self.assertFalse(audited["coverage"]["verified"])
        self.assertEqual(audited["reference"]["tracking"],
                         "idle_with_temporal_audit")

    def test_distant_match_is_flagged_for_review_without_calling_it_absent(self):
        first = [2, 3, 0, 0, 0, 2, 3]
        changed = [2, 0, 0, 0, 0, 2, 3]
        def record(animation, palette):
            return ((animation, 0), palette,
                    [(animation, index, False) if color else None
                     for index, color in enumerate(palette)])
        report = propose_regions([record(0, first), record(1, first),
                                  record(2, changed)], 7, 1, {2, 3}, (0, 0),
                                 {"left": (0, 0), "right": (5, 0)},
                                 link_distance={"left": 0.01})
        self.assertEqual(report["coverage"]["review_required"],
                         {"left": 1, "right": 0})
        self.assertEqual(report["poses"][2]["regions"]["left"]["status"],
                         "proposed")
        self.assertTrue(report["poses"][2]["regions"]["left"]["review_required"])
        self.assertEqual(report["poses"][0]["regions"]["left"]["source_keys_by_index"],
                         {"2": [(0, 0, False)], "3": [(0, 1, False)]})

    def test_proposals_are_distinct_and_never_claim_verification(self):
        first = [2, 3, 0, 0, 0, 2, 3]
        second = [2, 0, 0, 0, 0, 0, 0]
        sources1 = [(i, 0, False) if color else None
                    for i, color in enumerate(first)]
        sources2 = [(7, 0, False)] + [None] * 6
        report = propose_regions([((0, 0), first, sources1),
                                  ((1, 0), second, sources2)],
                                 7, 1, {2, 3}, (0, 0),
                                 {"left": (0, 0), "right": (5, 0)})
        self.assertFalse(report["coverage"]["verified"])
        self.assertEqual(report["coverage"]["proposed_poses"], 2)
        self.assertEqual(report["poses"][1]["regions"]["right"]["status"],
                         "proposed_absent")
        self.assertEqual(report["coverage"]["review_required"],
                         {"left": 1, "right": 1})
        self.assertIn("fewer_candidates_than_sectors",
                      report["poses"][1]["regions"]["right"]["review_reasons"])
        self.assertEqual(report["coverage"]["conflicting_source_keys"], 0)
        self.assertEqual(report["coverage"]["seed_source_reuse"]["left"],
                         {"other_poses": 1, "poses_with_matches": 0,
                          "matched_pixels": 0})

    def test_reused_source_key_across_parts_is_reported(self):
        palette = [2, 0, 2]
        report = propose_regions([((0, 0), palette,
                                   [(1, 0, False), None, (1, 0, False)])],
                                 3, 1, {2}, (0, 0),
                                 {"left": (0, 0), "right": (2, 0)})
        self.assertEqual(report["coverage"]["conflicting_source_keys"], 1)
        self.assertEqual(report["coverage"]["conflict_reasons"]["multiple_parts"], 1)
        self.assertEqual(report["coverage"]["conflict_part_pairs"],
                         [{"parts": ["left", "right"], "source_keys": 1}])
        self.assertEqual(report["coverage"]["conflict_review_poses"], 1)
        self.assertEqual(report["coverage"]["conflict_review_priority"][0],
                         {"animation": 0, "frame": 0, "conflicting_keys": 1})
        self.assertEqual(report["coverage"]["review_required"],
                         {"left": 1, "right": 1})
        self.assertIn("source_key_conflict",
                      report["poses"][0]["regions"]["left"]["review_reasons"])
        with self.assertRaisesRegex(ValueError, "source key"):
            propose_regions([((0, 0), palette, [None, None, (2, 0, False)])],
                            3, 1, {2}, (0, 0), {"left": (0, 0)})

    def test_disconnected_regions_of_one_part_share_source_key(self):
        palette = [2, 0, 2]
        records = [((0, 0), palette,
                    [(1, 0, False), None, (1, 0, False)])]
        report = propose_regions(records, 3, 1, {2}, (0, 0),
                                 {"cape_top": (0, 0), "cape_tail": (2, 0)},
                                 part_groups={"cape_top": "cape",
                                              "cape_tail": "cape"})
        self.assertEqual(report["coverage"]["conflicting_source_keys"], 0)
        self.assertEqual(report["coverage"]["conflict_reasons"],
                         {"multiple_parts": 0, "selected_and_unselected": 0,
                          "both": 0})
        self.assertEqual(report["reference"]["part_groups"],
                         {"cape_top": "cape", "cape_tail": "cape"})
        with self.assertRaisesRegex(ValueError, "unknown sector"):
            propose_regions(records, 3, 1, {2}, (0, 0),
                            {"cape_top": (0, 0)},
                            part_groups={"missing": "cape"})

    def test_source_key_reused_outside_sector_is_flagged(self):
        first = [2, 0, 2]
        second = [2, 0, 2]
        report = propose_regions([
            ((0, 0), first, [(1, 0, False), None, (2, 0, False)]),
            ((1, 0), second, [(3, 0, False), None, (1, 0, False)]),
        ], 3, 1, {2}, (0, 0), {"left": (0, 0)})
        self.assertEqual(report["coverage"]["conflicting_source_keys"], 1)
        self.assertEqual(report["coverage"]["review_required"], {"left": 1})
        self.assertIn("source_key_conflict",
                      report["poses"][0]["regions"]["left"]["review_reasons"])
        self.assertEqual(report["coverage"]["seed_source_reuse"]["left"],
                         {"other_poses": 1, "poses_with_matches": 1,
                          "matched_pixels": 1})
        candidates = report["coverage"]["reuse_review_priority"]
        self.assertTrue(any(item["animation"] == 1 and item["frame"] == 0
                            and item["suggested_part"] == "left"
                            for item in candidates))

    def test_joint_assignment_flags_sector_that_is_not_candidate_nearest(self):
        first = [0] * 20
        second = [0] * 20
        first[1], first[15], first[19] = 2, 2, 6
        second[1], second[5], second[19] = 2, 2, 6
        def source(palette, animation):
            return [(animation, x, False) if value == 2 else None
                    for x, value in enumerate(palette)]
        report = propose_regions([
            ((0, 0), first, source(first, 0)),
            ((1, 0), second, source(second, 1)),
        ], 20, 1, {2}, (0, 0), {"left": (1, 0), "right": (15, 0)})
        right = report["poses"][1]["regions"]["right"]
        self.assertEqual(right["seed"], [5, 0])
        self.assertIn("assigned_to_non_nearest_sector",
                      right["review_reasons"])


if __name__ == "__main__":
    unittest.main()
