"""Compare private region proposals against independently reviewed source masks.

Both inputs are local ROM-derived reports. This tool prints only counts and pose
identifiers; it does not export game images, tile bytes or source fingerprints.
An exact mask match validates this selection in the reconstructed pose, not in
every possible live graphics state.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path


def _source_key(value: object) -> tuple[int, int, bool]:
    if not isinstance(value, list) or len(value) != 3:
        raise ValueError("invalid source key")
    fingerprint, pixel, mode = value
    if isinstance(fingerprint, str):
        if len(fingerprint) != 16:
            raise ValueError("invalid source fingerprint")
        try:
            fingerprint = int(fingerprint, 16)
        except ValueError as error:
            raise ValueError("invalid source fingerprint") from error
    if (type(fingerprint) is not int or not 0 <= fingerprint < 1 << 64 or
            type(pixel) is not int or not 0 <= pixel < 64 or
            type(mode) is not bool):
        raise ValueError("invalid source key")
    return fingerprint, pixel, mode


def _pose_key(pose: dict) -> tuple[int, int]:
    animation, frame = pose.get("animation"), pose.get("frame")
    if (type(animation) is not int or animation < 0 or
            type(frame) is not int or frame < 0):
        raise ValueError("invalid pose identifier")
    return animation, frame


def compare_region_proposals(proposals: dict, reviewed: dict,
                             sector: str, indices: set[int]) -> dict:
    """Count exact/extra/missing source pixels for reviewed reconstructed poses."""
    if (proposals.get("format") != 1 or reviewed.get("format") != 1 or
            proposals.get("rom_sha256") != reviewed.get("rom_sha256") or
            proposals.get("type") != reviewed.get("type") or
            not isinstance(sector, str) or not sector or
            not indices or any(type(index) is not int or not 1 <= index <= 256
                               for index in indices)):
        raise ValueError("incompatible region comparison")
    predicted_rows = proposals.get("poses")
    reviewed_rows = reviewed.get("poses")
    if not isinstance(predicted_rows, list) or not isinstance(reviewed_rows, list):
        raise ValueError("region comparison needs pose lists")
    predicted = {_pose_key(row): row for row in predicted_rows}
    if len(predicted) != len(predicted_rows):
        raise ValueError("duplicate proposal pose")
    seen = set()
    differences = []
    exact = reviewed_flags = extra = missing = absent = 0
    for row in reviewed_rows:
        key = _pose_key(row)
        if key in seen:
            raise ValueError("duplicate reviewed pose")
        seen.add(key)
        if row.get("status") not in ("selected", "absent"):
            raise ValueError("reviewed pose has no decision")
        raw_expected = row.get("source_keys", [] if row["status"] == "absent" else None)
        if not isinstance(raw_expected, list):
            raise ValueError("reviewed pose lacks source keys")
        expected = {_source_key(value) for value in raw_expected}
        if (len(expected) != len(raw_expected) or
                (row["status"] == "absent" and expected) or
                (row["status"] == "selected" and not expected)):
            raise ValueError("invalid reviewed mask")
        if row["status"] == "absent":
            absent += 1
        proposal = predicted.get(key)
        if proposal is None or sector not in proposal.get("regions", {}):
            actual = set()
            review_required = True
            missing_proposal = True
        else:
            region = proposal["regions"][sector]
            if region.get("status") == "proposed_absent":
                actual = set()
            elif region.get("status") == "proposed":
                by_index = region.get("source_keys_by_index")
                if not isinstance(by_index, dict):
                    raise ValueError("proposal lacks per-index source keys")
                values = [value for index in indices
                          for value in by_index.get(str(index), [])]
                actual = {_source_key(value) for value in values}
            else:
                raise ValueError("invalid proposal status")
            review_required = bool(region.get("review_required"))
            missing_proposal = False
        reviewed_flags += review_required
        false_positive = actual - expected
        false_negative = expected - actual
        extra += len(false_positive)
        missing += len(false_negative)
        exact += not false_positive and not false_negative and not missing_proposal
        if false_positive or false_negative or missing_proposal:
            differences.append({"animation": key[0], "frame": key[1],
                                "extra": len(false_positive),
                                "missing": len(false_negative),
                                "proposal_missing": missing_proposal})
    return {"reviewed_poses": len(reviewed_rows), "exact_poses": exact,
            "reviewed_absences": absent, "proposals_flagged_for_review": reviewed_flags,
            "extra_source_keys": extra, "missing_source_keys": missing,
            "differences": differences}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--proposals", required=True, type=Path)
    parser.add_argument("--reviewed", required=True, type=Path)
    parser.add_argument("--sector", required=True)
    parser.add_argument("--index", type=int, required=True, action="append")
    args = parser.parse_args()
    try:
        result = compare_region_proposals(
            json.loads(args.proposals.read_text(encoding="utf-8")),
            json.loads(args.reviewed.read_text(encoding="utf-8")),
            args.sector, set(args.index))
    except (ValueError, KeyError) as error:
        parser.error(str(error))
    print(json.dumps(result, indent=2))
    if result["differences"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
