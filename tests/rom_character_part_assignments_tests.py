"""Synthetic semantic part coverage and source-reuse checks."""

from copy import deepcopy
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_part_assignments import (assignment_template,
                                            audit_assignments,
                                            observed_part_coverage,
                                            propose_exact_source_labels,
                                            propose_identical_pose_labels,
                                            propose_same_silhouette_labels,
                                            seed_part_from_section)


class PartAssignmentTests(unittest.TestCase):
    def test_observed_part_coverage_keeps_inherited_and_reuse_uncertain(self):
        inventory = {"format": 1, "rom_sha256": "a" * 64,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": 0, "frame": 0, "graphic_pair": 1,
                          "descriptor_offset": 100, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 2, "source_keys": [["01", 0, False]]},
                              {"id": 1, "area": 1, "source_keys": [["02", 1, False]]}]},
                         {"animation": 1, "frame": 0, "graphic_pair": 2,
                          "descriptor_offset": 200, "status": "needs_prior_animation"},
                         {"animation": 2, "frame": 0, "graphic_pair": 3,
                          "descriptor_offset": 300, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 1, "source_keys": [["01", 0, False]]}]}]}
        assignments = assignment_template(inventory)
        assignments["parts"] = ["shield"]
        assignments["poses"][0]["labels"] = {"0": "shield"}
        graph = {"rom_sha256": "a" * 64, "form_type": 3,
                 "observed_animations": [0, 1]}
        result = observed_part_coverage(inventory, assignments, graph, "shield")
        self.assertEqual(result["pose_references_in_observed_animations"], 2)
        self.assertEqual(result["references_with_part_label"], 1)
        self.assertEqual(result["inherited_references_without_pixels"], 1)
        self.assertEqual(result["colliding_uses_in_rendered_catalog"], 1)
        inventory["poses"][2]["components"][0]["source_keys"] = [["03", 0, False]]
        self.assertEqual(observed_part_coverage(inventory, assignments, graph,
                                                "shield")["colliding_uses_in_rendered_catalog"], 0)
        with self.assertRaisesRegex(ValueError, "does not match"):
            observed_part_coverage(inventory, assignments,
                                   {**graph, "rom_sha256": "b" * 64}, "shield")

    def test_complete_parts_detect_cross_pose_source_reuse(self):
        inventory = {"format": 1, "rom_sha256": "a" * 64,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": 0, "frame": 0, "graphic_pair": 1,
                          "descriptor_offset": 100, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 2, "source_keys": [["01", 0, False]]},
                              {"id": 1, "area": 3, "source_keys": [["02", 1, False]]}]},
                         {"animation": 1, "frame": 0, "graphic_pair": 2,
                          "descriptor_offset": 200, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 2, "source_keys": [["01", 0, False]]}]}]}
        assignments = assignment_template(inventory)
        assignments["parts"] = ["shield", "body"]
        assignments["poses"][0]["labels"] = {"0": "shield", "1": "body"}
        assignments["poses"][1]["labels"] = {"0": "shield"}
        self.assertTrue(audit_assignments(inventory, assignments)["complete"])
        wrong = deepcopy(assignments)
        wrong["poses"][1]["labels"]["0"] = "body"
        report = audit_assignments(inventory, wrong)
        self.assertFalse(report["complete"])
        self.assertEqual(report["conflicting_source_keys"], 1)
        omitted = deepcopy(assignments)
        omitted["poses"][0]["labels"].pop("1")
        self.assertFalse(audit_assignments(inventory, omitted)["complete"])
        self.assertEqual(audit_assignments(inventory, omitted)["labeled_pixels"], 4)

    def test_inherited_pose_blocks_completion(self):
        inventory = {"format": 1, "rom_sha256": "a" * 64,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": 4, "frame": 0, "graphic_pair": 2,
                          "descriptor_offset": 200,
                          "status": "needs_prior_animation"}]}
        assignments = assignment_template(inventory)
        assignments["parts"] = ["body"]
        report = audit_assignments(inventory, assignments)
        self.assertEqual(report["needs_prior_animation"], 1)
        self.assertFalse(report["complete"])

    def test_section_seeds_only_whole_components(self):
        inventory = {"format": 1, "rom_sha256": "a" * 64,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": 0, "frame": 0, "graphic_pair": 1,
                          "descriptor_offset": 100, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 2, "source_keys": [["01", 0, False]]},
                              {"id": 1, "area": 2, "source_keys": [
                                  ["02", 1, False], ["03", 2, False]]}]}]}
        section = {"rom_sha256": "a" * 64, "type": 3,
                   "form": "mickey_knight", "poses": [
                       {"animation": 0, "frame": 0, "graphic_pair": 1,
                        "descriptor_offset": 100, "source_keys": [
                            ["01", 0, False], ["02", 1, False]]}]}
        result, stats = seed_part_from_section(
            inventory, assignment_template(inventory), section, "shield")
        self.assertEqual(result["poses"][0]["labels"], {"0": "shield"})
        self.assertEqual(stats["partial_components"], 1)
        self.assertEqual(stats["selected_keys_unmatched"], 1)

    def test_exact_source_proposals_remain_unverified(self):
        inventory = {"format": 1, "rom_sha256": "a" * 64,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": 0, "frame": 0, "graphic_pair": 1,
                          "descriptor_offset": 100, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 2, "source_keys": [["01", 0, False]]},
                              {"id": 1, "area": 1, "source_keys": [["02", 0, False]]}]},
                         {"animation": 0, "frame": 1, "graphic_pair": 2,
                          "descriptor_offset": 200, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 3, "source_keys": [["01", 0, False]]},
                              {"id": 1, "area": 1, "source_keys": [["02", 0, False],
                                                                    ["03", 1, False]]}]}]}
        assignments = assignment_template(inventory)
        assignments["parts"] = ["plume", "body"]
        assignments["poses"][0]["labels"] = {"0": "plume", "1": "body"}
        proposals, stats = propose_exact_source_labels(inventory, assignments)
        self.assertEqual(proposals["status"], "unverified_proposals")
        self.assertEqual(proposals["poses"][1]["labels"], {"0": "plume"})
        self.assertEqual(stats["proposed_components"], 1)
        self.assertEqual(stats["unresolved_components"], 1)
        self.assertFalse(audit_assignments(inventory, assignments)["complete"])

    def test_shared_source_does_not_propose_a_part(self):
        inventory = {"format": 1, "rom_sha256": "a" * 64,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": 0, "frame": 0, "graphic_pair": 1,
                          "descriptor_offset": 100, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 1, "source_keys": [["01", 0, False]]}]},
                         {"animation": 0, "frame": 1, "graphic_pair": 2,
                          "descriptor_offset": 200, "status": "rendered",
                          "components": [
                              {"id": 0, "area": 1, "source_keys": [["01", 0, False]]},
                              {"id": 1, "area": 1, "source_keys": [["01", 0, False]]}]}]}
        assignments = assignment_template(inventory)
        assignments["parts"] = ["plume"]
        assignments["poses"][0]["labels"] = {"0": "plume"}
        proposals, stats = propose_exact_source_labels(inventory, assignments)
        self.assertEqual(proposals["poses"][1]["labels"], {})
        self.assertEqual(stats["shared_source_keys"], 1)
        self.assertEqual(stats["ambiguous_components"], 2)

    def test_identical_pose_proposes_same_mask_with_new_tile_source(self):
        inventory = {"format": 1, "rom_sha256": "a" * 64,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": frame, "frame": 0, "graphic_pair": frame,
                          "descriptor_offset": 100 + frame, "status": "rendered",
                          "visual_sha256": "a" * 64 if frame < 2 else "b" * 64,
                          "components": [
                              {"id": 0, "area": 2, "mask_sha256": "c" * 64,
                               "source_keys": [[f"{frame + 1:016x}", 0, False]]}]}
                         for frame in range(3)]}
        assignments = assignment_template(inventory)
        assignments["parts"] = ["plume"]
        assignments["poses"][0]["labels"] = {"0": "plume"}
        proposals, stats = propose_identical_pose_labels(inventory, assignments)
        self.assertEqual(proposals["poses"][1]["labels"], {"0": "plume"})
        self.assertEqual(proposals["poses"][2]["labels"], {})
        self.assertEqual(stats["proposed_components"], 1)
        self.assertEqual(stats["unresolved_components"], 1)

    def test_same_silhouette_suggests_label_across_palette_shade(self):
        inventory = {"format": 1, "rom_sha256": "a" * 64,
                     "type": 3, "form": "mickey_knight", "poses": [
                         {"animation": frame, "frame": 0, "graphic_pair": frame,
                          "descriptor_offset": 100 + frame, "status": "rendered",
                          "visual_sha256": f"{frame + 1:064x}",
                          "silhouette_sha256": "a" * 64,
                          "components": [
                              {"id": 0, "area": 2,
                               "mask_sha256": "c" * 64 if frame < 2 else "d" * 64,
                               "source_keys": [[f"{frame + 1:016x}", 0, False]]}]}
                         for frame in range(3)]}
        assignments = assignment_template(inventory)
        assignments["parts"] = ["plume"]
        assignments["poses"][0]["labels"] = {"0": "plume"}
        exact, _ = propose_identical_pose_labels(inventory, assignments)
        shaded, stats = propose_same_silhouette_labels(inventory, assignments)
        self.assertEqual(exact["poses"][1]["labels"], {})
        self.assertEqual(shaded["poses"][1]["labels"], {"0": "plume"})
        self.assertEqual(shaded["poses"][2]["labels"], {})
        self.assertEqual(stats["proposed_components"], 1)
        self.assertFalse(audit_assignments(inventory, assignments)["complete"])


if __name__ == "__main__":
    unittest.main()
