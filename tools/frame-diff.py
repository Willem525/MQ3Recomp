"""Compare native-resolution frames without storing game captures in Git.

Requires Pillow. Positive shifts sample the candidate to the right/down of
the reference. A contact sheet can be sampled with --frame-index.
"""

import argparse
from pathlib import Path

from PIL import Image, ImageChops, ImageStat


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--frame-index", type=int, help="zero-based frame in a candidate contact sheet")
    parser.add_argument("--roi", nargs=4, type=int, metavar=("X", "Y", "WIDTH", "HEIGHT"))
    parser.add_argument("--dx", type=int, default=0, help="candidate horizontal offset")
    parser.add_argument("--dy", type=int, default=0, help="candidate vertical offset")
    parser.add_argument("--require-exact", action="store_true", help="fail if any pixel differs")
    args = parser.parse_args()

    with Image.open(args.reference) as source:
        reference = source.convert("RGB")
    with Image.open(args.candidate) as source:
        candidate = source.convert("RGB")

    if args.frame_index is not None:
        width, height = reference.size
        if (args.frame_index < 0 or candidate.width % width or candidate.height % height or
                args.frame_index >= candidate.width // width * (candidate.height // height)):
            parser.error("frame index or contact-sheet dimensions are invalid")
        columns = candidate.width // width
        x = args.frame_index % columns * width
        y = args.frame_index // columns * height
        candidate = candidate.crop((x, y, x + width, y + height))

    x, y, width, height = args.roi or (0, 0, *reference.size)
    reference_box = (x, y, x + width, y + height)
    candidate_box = (x + args.dx, y + args.dy, x + args.dx + width, y + args.dy + height)
    if (width <= 0 or height <= 0 or x < 0 or y < 0 or
            reference_box[2] > reference.width or reference_box[3] > reference.height or
            candidate_box[0] < 0 or candidate_box[1] < 0 or
            candidate_box[2] > candidate.width or candidate_box[3] > candidate.height):
        parser.error("ROI or shifted candidate region lies outside the image")

    difference = ImageChops.difference(reference.crop(reference_box), candidate.crop(candidate_box))
    total = width * height
    exact = sum(pixel == (0, 0, 0) for pixel in difference.get_flattened_data())
    mean_error = sum(ImageStat.Stat(difference).mean) / 3
    print(f"ROI=({x},{y},{width},{height}) shift=({args.dx},{args.dy}) "
          f"exact={exact}/{total} ({exact / total:.3%}) mean_rgb_error={mean_error:.6f}")
    return int(args.require_exact and exact != total)


if __name__ == "__main__":
    raise SystemExit(main())
