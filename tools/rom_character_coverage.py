"""Measure visible source-key coverage of private audited character sections.

Only numerical counts are printed. No ROM graphics, saves or fingerprints are
written by this tool. Each survey is checked against the full pose catalog.
"""

from __future__ import annotations

import argparse
from collections import Counter
import json
from pathlib import Path

from character_forms import profile_from_sections
from character_frames import read_capture
from rom_character_section_shades import decode_keys, survey_observations


def coverage_counts(observations: list[tuple[list, list[int]]],
                    surveys: list[dict]) -> dict:
    if not surveys or any(len(survey.get("poses", [])) != len(observations)
                          for survey in surveys):
        raise ValueError("section pose counts differ")
    totals = Counter()
    per_pose = []
    for index, (sources, palette) in enumerate(observations):
        if len(sources) != len(palette):
            raise ValueError("source and palette dimensions differ")
        owned = set()
        for survey in surveys:
            keys = decode_keys(survey["poses"][index])
            if owned & keys:
                raise ValueError("section source keys overlap in a pose")
            owned.update(keys)
        visible = covered = 0
        for key, color_index in zip(sources, palette):
            if key is None:
                continue
            visible += 1
            if key in owned:
                covered += 1
            else:
                totals[("uncovered_palette", color_index - 1)] += 1
        if covered > visible:
            raise ValueError("coverage exceeds visible pixels")
        totals["visible_pixels"] += visible
        totals["covered_pixels"] += covered
        per_pose.append((visible, covered))
    return {"poses": len(observations),
            "visible_pixels": totals["visible_pixels"],
            "covered_pixels": totals["covered_pixels"],
            "coverage_percent": round(100 * totals["covered_pixels"] /
                                      totals["visible_pixels"], 2)
                                if totals["visible_pixels"] else 0.0,
            "fully_covered_poses": sum(visible == covered for visible, covered in per_pose),
            "uncovered_by_raw_palette_index": {
                str(key[1]): count for key, count in totals.items()
                if isinstance(key, tuple) and key[0] == "uncovered_palette"}}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--graphics-index", type=Path, required=True)
    parser.add_argument("--pose-catalog", type=Path, required=True)
    parser.add_argument("--bank-catalog", type=Path, required=True)
    parser.add_argument("--palette-capture", type=Path, required=True)
    parser.add_argument("--section", type=Path, action="append", required=True)
    args = parser.parse_args()
    try:
        rom = args.rom.read_bytes()
        graphics = json.loads(args.graphics_index.read_text(encoding="utf-8"))
        poses = json.loads(args.pose_catalog.read_text(encoding="utf-8"))
        catalog = json.loads(args.bank_catalog.read_text(encoding="utf-8"))
        surveys = [json.loads(path.read_text(encoding="utf-8"))
                   for path in args.section]
        profile_from_sections(catalog, poses, surveys,
                              {("knight", survey["section"]): 0x03E0
                               for survey in surveys})
        palette = next(read_capture(args.palette_capture))[1].palette
        _, _, observations = survey_observations(
            rom, graphics, poses, surveys[0], palette)
        result = coverage_counts(observations, surveys)
    except (KeyError, OSError, StopIteration, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
