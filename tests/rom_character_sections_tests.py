"""Synthetic checks for observed retained-OBJ predecessor selection."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_sections import (observed_pose_predecessors,
                                    observed_pose_predecessors_from_graphs,
                                    parse_pose_annotations,
                                    expand_annotations_by_visual)


class ObservedSectionPredecessorTests(unittest.TestCase):
    def test_reviewed_decisions_copy_only_to_identical_images(self):
        inventory = {"rom_sha256": "a" * 64, "type": 3, "poses": [
            {"animation": 1, "frame": 0, "status": "rendered",
             "visual_sha256": "1" * 64},
            {"animation": 2, "frame": 0, "status": "rendered",
             "visual_sha256": "1" * 64},
            {"animation": 3, "frame": 0, "status": "rendered",
             "visual_sha256": "2" * 64},
            {"animation": 4, "frame": 0, "status": "rendered",
             "visual_sha256": "2" * 64}]}
        self.assertEqual(expand_annotations_by_visual(
            {(1, 0): None, (3, 0): (4, 5)}, inventory, "a" * 64, 3),
            {(1, 0): None, (2, 0): None,
             (3, 0): (4, 5), (4, 0): (4, 5)})
        with self.assertRaisesRegex(ValueError, "conflicting"):
            expand_annotations_by_visual(
                {(1, 0): None, (2, 0): (4, 5)}, inventory, "a" * 64, 3)
        with self.assertRaisesRegex(ValueError, "missing"):
            expand_annotations_by_visual(
                {(5, 0): None}, inventory, "a" * 64, 3)
        with self.assertRaisesRegex(ValueError, "does not match"):
            expand_annotations_by_visual({}, inventory, "b" * 64, 3)

    def test_private_annotations_require_matching_identity_and_unique_poses(self):
        data = {"format": 1, "rom_sha256": "a" * 64, "type": 3,
                "section": "shield-yellow", "poses": [
                    {"animation": 2, "frame": 0, "select": [115, 65]},
                    {"animation": 2, "frame": 1, "absent": True}]}
        self.assertEqual(parse_pose_annotations(data, "a" * 64, 3,
                                                "shield-yellow"),
                         {(2, 0): (115, 65), (2, 1): None})
        with self.assertRaisesRegex(ValueError, "do not match"):
            parse_pose_annotations(data, "b" * 64, 3, "shield-yellow")
        with self.assertRaisesRegex(ValueError, "duplicate"):
            parse_pose_annotations({**data, "poses": [*data["poses"],
                                    data["poses"][0]]}, "a" * 64, 3,
                                   "shield-yellow")

    def test_multi_component_annotations_are_validated_and_reused(self):
        data = {"format": 1, "rom_sha256": "a" * 64, "type": 4,
                "section": "cape", "poses": [
                    {"animation": 0, "frame": 0,
                     "select_many": [[3, 4], [8, 9]]}]}
        parsed = parse_pose_annotations(data, "a" * 64, 4, "cape")
        self.assertEqual(parsed, {(0, 0): ((3, 4), (8, 9))})
        inventory = {"rom_sha256": "a" * 64, "type": 4, "poses": [
            {"animation": 0, "frame": 0, "status": "rendered",
             "visual_sha256": "1" * 64},
            {"animation": 1, "frame": 0, "status": "rendered",
             "visual_sha256": "1" * 64}]}
        self.assertEqual(expand_annotations_by_visual(
            parsed, inventory, "a" * 64, 4),
            {(0, 0): ((3, 4), (8, 9)), (1, 0): ((3, 4), (8, 9))})
        invalid = {**data, "poses": [
            {"animation": 0, "frame": 0,
             "select_many": [[3, 4], [3, 4]]}]}
        with self.assertRaisesRegex(ValueError, "multi-component"):
            parse_pose_annotations(invalid, "a" * 64, 4, "cape")

    def test_requires_one_complete_state_and_never_resolves_unknown_edge(self):
        variants = {"rom_sha256": "a" * 64, "forms": [{"type": 3,
                    "dependent_poses": [
                        {"animation": 11, "frame": 0, "complete_groups": [
                            {"predecessors": [9, 10]},
                            {"predecessors": [12]}]},
                        {"animation": 22, "frame": 0, "complete_groups": [
                            {"predecessors": [8]}]}]}]}
        graph = {"rom_sha256": "a" * 64, "form_type": 3,
                 "dependent_transition_states": {"resolved": [
                     {"animation": 11, "frame": 0, "predecessor": 10,
                      "complete_group": 0}], "unresolved": []}}
        self.assertEqual(observed_pose_predecessors(graph, variants, 3,
                                                    "a" * 64), {(11, 0): 10})
        divergent = {**graph, "dependent_transition_states": {
            "resolved": [*graph["dependent_transition_states"]["resolved"],
                         {"animation": 11, "frame": 0, "predecessor": 12,
                          "complete_group": 1}], "unresolved": []}}
        self.assertEqual(observed_pose_predecessors(divergent, variants, 3,
                                                    "a" * 64), {})
        uncertain = {**graph, "dependent_transition_states": {
            "resolved": graph["dependent_transition_states"]["resolved"],
            "unresolved": [{"animation": 11, "frame": 0,
                            "predecessor": 13}]}}
        self.assertEqual(observed_pose_predecessors(uncertain, variants, 3,
                                                    "a" * 64), {})
        with self.assertRaisesRegex(ValueError, "invalid retained state"):
            observed_pose_predecessors({**graph, "dependent_transition_states": {
                "resolved": [{"animation": 11, "frame": 0,
                              "predecessor": 8, "complete_group": 0}],
                "unresolved": []}}, variants, 3, "a" * 64)

    def test_combines_independent_replays_without_hiding_conflicts(self):
        variants = {"rom_sha256": "a" * 64, "forms": [{"type": 3,
                    "dependent_poses": [
                        {"animation": 11, "frame": 0, "complete_groups": [
                            {"predecessors": [10]}, {"predecessors": [12]}]},
                        {"animation": 22, "frame": 0, "complete_groups": [
                            {"predecessors": [21]}]}]}]}
        def graph(animation, predecessor, group):
            return {"rom_sha256": "a" * 64, "form_type": 3,
                    "dependent_transition_states": {"resolved": [
                        {"animation": animation, "frame": 0,
                         "predecessor": predecessor, "complete_group": group}],
                        "unresolved": []}}
        first = graph(11, 10, 0)
        second = graph(22, 21, 0)
        self.assertEqual(observed_pose_predecessors_from_graphs(
            [first, second], variants, 3, "a" * 64),
            {(11, 0): 10, (22, 0): 21})
        self.assertEqual(observed_pose_predecessors_from_graphs(
            [first, second, graph(11, 12, 1)], variants, 3, "a" * 64),
            {(22, 0): 21})
        with self.assertRaisesRegex(ValueError, "match the ROM form"):
            observed_pose_predecessors_from_graphs(
                [first, {**second, "rom_sha256": "b" * 64}],
                variants, 3, "a" * 64)


if __name__ == "__main__":
    unittest.main()
