"""Build a private contact atlas of ROM character poses.

All generated images and metadata are derived from the user's local ROM and
must stay in an ignored build-* directory or outside the repository. A pose
that needs unknown earlier OBJ tiles is recorded but never rendered with
invented or zero-filled graphics.
"""

from __future__ import annotations

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path

from PIL import Image, ImageDraw

from character_frames import ensure_private_output, read_capture, render_region
from rom_character_graphics import animation_dependencies
from rom_character_preview import make_pose_snapshot, pose_history


CELL_WIDTH, CELL_HEIGHT = 180, 185
PAGE_COLUMNS, PAGE_ROWS = 8, 5


def write_atlas(rom: bytes, graphics: dict, catalog: dict,
                captures: dict[int, Path], output: Path) -> dict[int, Counter]:
    ensure_private_output(output)
    if output.exists() and any(output.iterdir()):
        raise ValueError("atlas output directory must be empty")
    rom_hash = hashlib.sha256(rom).hexdigest()
    if graphics.get("rom_sha256") != rom_hash or catalog.get("rom_sha256") != rom_hash:
        raise ValueError("ROM hash does not match the private catalogs")
    forms = {form["type"]: form for form in catalog["forms"]}
    banks = {bank["bank_offset"]: bank for bank in graphics["entries"]}
    if not captures or any(type_number not in forms for type_number in captures):
        raise ValueError("unknown or missing character type")
    palettes = {type_number: next(read_capture(path))[1].palette
                for type_number, path in captures.items()}
    output.mkdir(parents=True, exist_ok=True)
    results = {}
    for type_number, palette in palettes.items():
        form = forms[type_number]
        bank = banks[form["bank_offset"]]
        form_output = output / f"type-{type_number:02}"
        form_output.mkdir()
        entries = []
        counts = Counter()
        for animation in form["animations"]:
            dependencies = animation_dependencies(rom, bank, animation)
            for frame, (pose, dependency) in enumerate(zip(animation["poses"], dependencies)):
                entry = {"animation": animation["number"], "frame": frame,
                         "graphic_pair": pose["graphic_pair"],
                         "descriptor_offset": pose["descriptor_offset"]}
                if dependency["requires_prior_animation"]:
                    entry["status"] = "needs_prior_animation"
                    entry["missing_tiles"] = dependency["requires_prior_animation"]
                    counts[entry["status"]] += 1
                    entries.append((entry, None))
                    continue
                snapshot = make_pose_snapshot(
                    rom, bank, pose["descriptor_offset"], pose["graphic_pair"],
                    palette, preceding_pairs=pose_history(animation, frame))
                image, _, _ = render_region(snapshot, (0, 0, 240, 160))
                bounds = image.getbbox()
                if bounds is None:
                    entry["status"] = "empty"
                    entries.append((entry, None))
                else:
                    entry["status"] = "rendered"
                    image = image.crop(bounds)
                    filename = f"a{animation['number']:03}f{frame:03}.png"
                    image.save(form_output / filename)
                    entry["image"] = filename
                    entries.append((entry, image))
                counts[entry["status"]] += 1
        for page_start in range(0, len(entries), PAGE_COLUMNS * PAGE_ROWS):
            sheet = Image.new("RGB", (PAGE_COLUMNS * CELL_WIDTH,
                                      PAGE_ROWS * CELL_HEIGHT), "#4c5260")
            draw = ImageDraw.Draw(sheet)
            for index, (entry, image) in enumerate(entries[page_start:page_start + PAGE_COLUMNS * PAGE_ROWS]):
                left = (index % PAGE_COLUMNS) * CELL_WIDTH
                top = (index // PAGE_COLUMNS) * CELL_HEIGHT
                draw.text((left + 5, top + 5),
                          f"a{entry['animation']:02}f{entry['frame']:02}", fill="white")
                if image is None:
                    draw.text((left + 5, top + 29), entry["status"], fill="#ffd36f")
                    continue
                factor = min(3, (CELL_WIDTH - 8) / image.width,
                             (CELL_HEIGHT - 31) / image.height)
                size = (max(1, round(image.width * factor)),
                        max(1, round(image.height * factor)))
                scaled = image.resize(size, Image.Resampling.NEAREST)
                x = left + (CELL_WIDTH - size[0]) // 2
                y = top + 29 + (CELL_HEIGHT - 31 - size[1]) // 2
                sheet.paste(scaled, (x, y), scaled)
            sheet.save(form_output / f"contact-{page_start // (PAGE_COLUMNS * PAGE_ROWS):02}.png")
        (form_output / "manifest.json").write_text(
            json.dumps({"rom_sha256": rom_hash, "type": type_number,
                        "poses": [entry for entry, _ in entries]}, indent=2) + "\n",
            encoding="utf-8")
        results[type_number] = counts
    return results


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", required=True, type=Path)
    parser.add_argument("--graphics-index", required=True, type=Path)
    parser.add_argument("--pose-catalog", required=True, type=Path)
    parser.add_argument("--capture", nargs=2, action="append", required=True,
                        metavar=("TYPE", "F8_BIN"))
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    captures = {int(type_number): Path(path) for type_number, path in args.capture}
    if len(captures) != len(args.capture):
        parser.error("each character type requires one capture palette")
    try:
        results = write_atlas(args.rom.read_bytes(),
                              json.loads(args.graphics_index.read_text(encoding="utf-8")),
                              json.loads(args.pose_catalog.read_text(encoding="utf-8")),
                              captures, args.out)
    except (ValueError, StopIteration) as error:
        parser.error(str(error))
    for type_number, counts in results.items():
        print(f"type {type_number}: {dict(counts)}")
    print(f"private atlas: {args.out}")


if __name__ == "__main__":
    main()
