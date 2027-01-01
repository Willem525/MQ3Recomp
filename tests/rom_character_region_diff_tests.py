"""Synthetic differential checks for local, reviewed character masks."""

from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from rom_character_region_diff import compare_region_proposals


class RegionDifferenceTests(unittest.TestCase):
    def test_palette_filter_exposes_spill_and_missing_pose(self):
        fingerprint = 0x1234
        source = lambda pixel: [fingerprint, pixel, False]
        reviewed_source = lambda pixel: [f"{fingerprint:016x}", pixel, False]
        proposals = {"format": 1, "rom_sha256": "a" * 64, "type": 2,
                     "poses": [
                         {"animation": 0, "frame": 0, "regions": {
                             "panel": {"status": "proposed",
                                       "source_keys_by_index": {
                                           "2": [source(1)], "3": [source(2)]}}}},
                         {"animation": 0, "frame": 1, "regions": {
                             "panel": {"status": "proposed",
                                       "review_required": True,
                                       "source_keys_by_index": {"2": [source(3)]}}}},
                     ]}
        reviewed = {"format": 1, "rom_sha256": "a" * 64, "type": 2,
                    "poses": [
                        {"animation": 0, "frame": 0, "status": "selected",
                         "source_keys": [reviewed_source(1)]},
                        {"animation": 0, "frame": 1, "status": "absent"},
                        {"animation": 1, "frame": 0, "status": "selected",
                         "source_keys": [reviewed_source(4)]},
                    ]}
        result = compare_region_proposals(proposals, reviewed, "panel", {2})
        self.assertEqual({key: value for key, value in result.items()
                          if key != "differences"},
                         {"reviewed_poses": 3, "exact_poses": 1,
                          "reviewed_absences": 1,
                          "proposals_flagged_for_review": 2,
                          "extra_source_keys": 1, "missing_source_keys": 1})
        self.assertEqual([(row["animation"], row["frame"])
                          for row in result["differences"]], [(0, 1), (1, 0)])
        with self.assertRaisesRegex(ValueError, "incompatible"):
            compare_region_proposals(proposals, reviewed | {"type": 3},
                                     "panel", {2})


if __name__ == "__main__":
    unittest.main()
