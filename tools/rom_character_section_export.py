"""Export audited ROM section masks and one idle preview to a private directory.

The output contains graphics and source fingerprints from the user's ROM.
Keep it under an ignored build-* directory or outside this repository.
"""

from __future__ import annotations

import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import struct

from character_forms import profile_from_sections
from character_frames import ensure_private_output, read_capture, render_region
from rom_character_preview import make_pose_snapshot


def section_keys(survey: dict) -> set[tuple[int, int, bool]]:
    return {(int(key[0], 16), key[1], key[2])
            for pose in survey["poses"] for key in pose.get("source_keys", [])}


def build_section_entry(survey: dict, sources: list, palette_map: list[int],
                        crop: tuple[int, int, int, int], name: str) -> dict:
    """Bind a complete source-key survey to visible pixels of its idle pose."""
    keys = section_keys(survey)
    if not keys or any(color256 for _, _, color256 in keys):
        raise ValueError("section has no supported 4bpp source keys")
    grouped: dict[int, int] = defaultdict(int)
    for fingerprint, pixel, _ in keys:
        grouped[fingerprint] |= 1 << pixel
    left, top, width, height = crop
    visible = []
    indices = set()
    for y in range(top, top + height):
        for x in range(left, left + width):
            offset = y * 240 + x
            if sources[offset] in keys:
                index = palette_map[offset] - 1
                if not 1 <= index <= 15:
                    raise ValueError("section preview has unsupported palette index")
                indices.add(index)
                visible.append((y - top) * width + (x - left))
    seed = survey["idle"]
    seed_position = (seed["y"] - top) * width + (seed["x"] - left)
    if not visible or seed_position not in visible:
        raise ValueError("audited idle seed is missing from the preview")
    return {"form": "knight", "name": name,
            "preview_palette_indices": sorted(indices),
            "preview_size": [width, height], "preview_pixels": visible,
            "rules": [{"tile_hash": f"{fingerprint:016x}",
                       "pixel_mask": f"{mask:016x}"}
                      for fingerprint, mask in sorted(grouped.items())]}


def export_knight(rom_path: Path, graphics_path: Path, poses_path: Path,
                  catalog_path: Path, capture_path: Path,
                  surveys: list[tuple[Path, str]], output: Path) -> dict:
    ensure_private_output(output)
    if output.exists() and any(output.iterdir()):
        raise ValueError("private export directory must be empty")
    rom = rom_path.read_bytes()
    digest = hashlib.sha256(rom).hexdigest()
    graphics = json.loads(graphics_path.read_text(encoding="utf-8"))
    poses = json.loads(poses_path.read_text(encoding="utf-8"))
    catalog = json.loads(catalog_path.read_text(encoding="utf-8"))
    if any(source.get("rom_sha256") != digest for source in (graphics, poses, catalog)):
        raise ValueError("ROM and private catalogs do not match")
    reviewed = [(json.loads(path.read_text(encoding="utf-8")), name)
                for path, name in surveys]
    if not reviewed:
        raise ValueError("no reviewed Knight sections")
    # This audit checks every ROM pose and rejects unresolved or overlapping keys.
    profile_from_sections(catalog, poses, [item for item, _ in reviewed],
                          {("knight", item["section"]): 0x03E0
                           for item, _ in reviewed})
    form = next(item for item in poses["forms"] if item["label"] == "mickey_knight")
    bank = next(item for item in graphics["entries"]
                if item["bank_offset"] == form["bank_offset"])
    animation = next(item for item in form["animations"] if item["number"] == 0)
    pose = animation["poses"][0]
    palette = next(read_capture(capture_path))[1].palette
    snapshot = make_pose_snapshot(rom, bank, pose["descriptor_offset"],
                                  pose["graphic_pair"], palette)
    sources = [None] * (240 * 160)
    image, _, palette_map = render_region(snapshot, (0, 0, 240, 160),
                                          source_map=sources)
    bounds = image.getbbox()
    if bounds is None:
        raise ValueError("Knight idle preview is empty")
    left, top, right, bottom = bounds
    crop = (left, top, right - left, bottom - top)
    sections = [build_section_entry(item, sources, palette_map, crop, name)
                for item, name in reviewed]
    occupied = set()
    for section in sections:
        pixels = set(section["preview_pixels"])
        if occupied & pixels:
            raise ValueError("idle preview sections overlap")
        occupied |= pixels
    output.mkdir(parents=True, exist_ok=True)
    image.crop(bounds).save(output / "idle.png")
    width, height = crop[2:]
    local_indices = [palette_map[y * 240 + x]
                     for y in range(top, bottom) for x in range(left, right)]
    (output / "idle.palmap").write_bytes(
        b"MQ3PAL01" + struct.pack("<HH", width, height) +
        struct.pack(f"<{len(local_indices)}H", *local_indices))
    manifest = {"character": "Mickey", "form": "armor1", "default_pose": 0,
                "poses": [{"last_observed": "idle.png"}],
                "frames": [{"file": "idle.png", "palette_map": "idle.palmap"}]}
    (output / "manifest.json").write_text(json.dumps(manifest) + "\n", encoding="utf-8")
    result = {"format": 1, "rom_sha256": digest, "sections": sections}
    (output / "knight-sections.json").write_text(
        json.dumps(result, ensure_ascii=False, separators=(",", ":")) + "\n",
        encoding="utf-8")
    return {"sections": len(sections), "preview_pixels": len(occupied),
            "source_pixels": sum(len(section_keys(item)) for item, _ in reviewed)}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rom", type=Path, required=True)
    parser.add_argument("--graphics-index", type=Path, required=True)
    parser.add_argument("--pose-catalog", type=Path, required=True)
    parser.add_argument("--bank-catalog", type=Path, required=True)
    parser.add_argument("--palette-capture", type=Path, required=True)
    parser.add_argument("--section", nargs=2, action="append", required=True,
                        metavar=("SURVEY_JSON", "DISPLAY_NAME"))
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = export_knight(args.rom, args.graphics_index, args.pose_catalog,
                               args.bank_catalog, args.palette_capture,
                               [(Path(path), name) for path, name in args.section],
                               args.out)
    except (KeyError, OSError, StopIteration, ValueError) as error:
        parser.error(str(error))
    print(result)


if __name__ == "__main__":
    main()
