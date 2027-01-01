"""Catalog OBJ animation frames from local MQ3VID04 captures.

The capture and exported images contain game graphics. Keep them on the user's
computer; this tool and its tests contain only generic GBA decoding logic.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import struct


SCREEN_WIDTH = 240
SCREEN_HEIGHT = 160
RECORD_SIZE = 103326
SHAPES = (
    ((8, 8), (16, 16), (32, 32), (64, 64)),
    ((16, 8), (32, 8), (32, 16), (64, 32)),
    ((8, 16), (8, 32), (16, 32), (32, 64)),
)


@dataclass(frozen=True)
class Snapshot:
    registers: bytes
    oam: bytes
    palette: bytes
    vram: bytes


def read_capture(path: Path):
    with path.open("rb") as source:
        if source.read(8) != b"MQ3VID04":
            raise ValueError(f"{path}: expected MQ3VID04 capture")
        count_data = source.read(4)
        if len(count_data) != 4:
            raise ValueError(f"{path}: truncated capture header")
        count = struct.unpack("<I", count_data)[0]
        if count > 100_000:
            raise ValueError(f"{path}: implausible frame count")
        for number in range(count):
            record = source.read(RECORD_SIZE)
            if len(record) != RECORD_SIZE:
                raise ValueError(f"{path}: truncated frame {number}")
            yield number, Snapshot(record[14:238], record[238:1262],
                                   record[1262:2286], record[2286:100590])
        if source.read(1):
            raise ValueError(f"{path}: unexpected trailing data")


def halfword(data: bytes, offset: int) -> int:
    return data[offset] | (data[offset + 1] << 8)


def object_info(snapshot: Snapshot, number: int):
    base = number * 8
    attr0 = halfword(snapshot.oam, base)
    attr1 = halfword(snapshot.oam, base + 2)
    attr2 = halfword(snapshot.oam, base + 4)
    shape = attr0 >> 14
    affine = bool(attr0 & 0x100)
    mode = (attr0 >> 10) & 3
    if shape == 3 or mode >= 2 or (not affine and attr0 & 0x200):
        return None
    width, height = SHAPES[shape][attr1 >> 14]
    scale = 2 if affine and attr0 & 0x200 else 1
    box_width, box_height = width * scale, height * scale
    x_origin, y_origin = attr1 & 511, attr0 & 255
    left = x_origin - 512 if x_origin >= SCREEN_WIDTH else x_origin
    top = y_origin - 256 if y_origin + box_height > 256 else y_origin
    return {
        "number": number, "attr0": attr0, "attr1": attr1, "attr2": attr2,
        "width": width, "height": height, "box_width": box_width,
        "box_height": box_height, "x": left, "y": top,
        "affine": affine, "color256": bool(attr0 & 0x2000),
        "priority": (attr2 >> 10) & 3,
    }


def color_rgba(snapshot: Snapshot, index: int) -> tuple[int, int, int, int]:
    color = halfword(snapshot.palette, 512 + index * 2)
    expand = lambda value: (value << 3) | (value >> 2)
    return (expand(color & 31), expand((color >> 5) & 31),
            expand((color >> 10) & 31), 255)


def tile_hash(tile: bytes) -> int:
    """FNV-1a fingerprint of one 32-byte VRAM tile; carries no tile bytes."""
    value = 0xCBF29CE484222325
    for byte in tile:
        value = ((value ^ byte) * 0x100000001B3) & 0xFFFFFFFFFFFFFFFF
    return value


def object_pixels(snapshot: Snapshot, info: dict, region: tuple[int, int, int, int],
                  with_source: bool = False):
    """Yield screen positions and colors for one OBJ, before BG occlusion."""
    rx, ry, rw, rh = region
    attr0, attr1, attr2 = info["attr0"], info["attr1"], info["attr2"]
    width, height = info["width"], info["height"]
    box_width, box_height = info["box_width"], info["box_height"]
    linear = bool(halfword(snapshot.registers, 0) & 0x10)
    units = 2 if info["color256"] else 1
    start_tile = attr2 & 1023
    display_mode = halfword(snapshot.registers, 0) & 7
    if display_mode >= 3 and start_tile < 512:
        return
    if not linear and info["color256"]:
        start_tile &= ~1
    stride = width // 8 * units if linear else 32
    matrix = None
    if info["affine"]:
        matrix_base = 6 + ((attr1 >> 9) & 31) * 32
        matrix = [struct.unpack_from("<h", snapshot.oam, matrix_base + i * 8)[0]
                  for i in range(4)]
    for y in range(box_height):
        screen_y = ((attr0 & 255) + y) & 255
        if screen_y < ry or screen_y >= ry + rh or screen_y >= SCREEN_HEIGHT:
            continue
        for x in range(box_width):
            screen_x = info["x"] + x
            if screen_x < rx or screen_x >= rx + rw or screen_x >= SCREEN_WIDTH:
                continue
            sx, sy = x, y
            if matrix is not None:
                dx, dy = x - box_width // 2, y - box_height // 2
                sx = ((matrix[0] * dx + matrix[1] * dy) >> 8) + width // 2
                sy = ((matrix[2] * dx + matrix[3] * dy) >> 8) + height // 2
                if sx < 0 or sy < 0 or sx >= width or sy >= height:
                    continue
            else:
                if attr1 & 0x1000:
                    sx = width - 1 - x
                if attr1 & 0x2000:
                    sy = height - 1 - y
            tile = (start_tile + sy // 8 * stride + sx // 8 * units) & 1023
            offset = 0x10000 + ((tile * 32 +
                ((sy & 7) * 8 + (sx & 7) if info["color256"] else
                 (sy & 7) * 4 + (sx & 7) // 2)) & 0x7FFF)
            byte = snapshot.vram[offset]
            index = byte if info["color256"] else (byte >> ((sx & 1) * 4)) & 15
            if index:
                palette_index = index if info["color256"] else (attr2 >> 12) * 16 + index
                sample = (screen_x - rx, screen_y - ry,
                          color_rgba(snapshot, palette_index), palette_index)
                if with_source:
                    address = offset - 0x10000
                    physical_tile = address // 32
                    local_pixel = (address % 32) * (1 if info["color256"] else 2)
                    if not info["color256"]:
                        local_pixel += sx & 1
                    yield (*sample, physical_tile, local_pixel, info["color256"])
                else:
                    yield sample


def render_region(snapshot: Snapshot, region: tuple[int, int, int, int],
                  selected: set[int] | None = None,
                  palette_banks: set[int] | None = None,
                  source_map: list[tuple[int, int, bool] | None] | None = None,
                  location_map: list[tuple[int, int, bool] | None] | None = None,
                  object_map: list[int | None] | None = None):
    from PIL import Image

    x, y, width, height = region
    image = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    pixels = image.load()
    priority = [4] * (width * height)
    palette_map = [0] * (width * height)  # zero is transparent; all OBJ indices are shifted by one
    if source_map is not None and len(source_map) != width * height:
        raise ValueError("source map dimensions do not match region")
    if source_map is not None:
        source_map[:] = [None] * len(source_map)
    if location_map is not None and len(location_map) != width * height:
        raise ValueError("location map dimensions do not match region")
    if location_map is not None:
        location_map[:] = [None] * len(location_map)
    if object_map is not None and len(object_map) != width * height:
        raise ValueError("object map dimensions do not match region")
    if object_map is not None:
        object_map[:] = [None] * len(object_map)
    hashes: dict[int, int] = {}
    included = []
    for number in range(128):
        if selected is not None and number not in selected:
            continue
        info = object_info(snapshot, number)
        if info is None:
            continue
        bank = 0 if info["color256"] else (info["attr2"] >> 12) & 15
        if palette_banks is not None and bank not in palette_banks:
            continue
        if info["x"] >= x + width or info["x"] + info["box_width"] <= x:
            continue
        if info["y"] >= y + height or info["y"] + info["box_height"] <= y:
            continue
        drawn = False
        for sample in object_pixels(snapshot, info, region,
                                    with_source=(source_map is not None or
                                                 location_map is not None)):
            px, py, rgba, palette_index = sample[:4]
            position = py * width + px
            if info["priority"] < priority[position]:
                pixels[px, py] = rgba
                palette_map[position] = palette_index + 1
                if object_map is not None:
                    object_map[position] = number
                if source_map is not None or location_map is not None:
                    tile, local_pixel, color256 = sample[4:]
                    if source_map is not None:
                        if tile not in hashes:
                            begin = 0x10000 + tile * 32
                            hashes[tile] = tile_hash(snapshot.vram[begin:begin + 32])
                        source_map[position] = (hashes[tile], local_pixel, color256)
                    if location_map is not None:
                        location_map[position] = (tile, local_pixel, color256)
                priority[position] = info["priority"]
                drawn = True
        if drawn:
            included.append(number)
    return image, included, palette_map


def flood_palette_region(palette_map: list[int], width: int, height: int,
                         x: int, y: int) -> set[tuple[int, int]]:
    """Find the connected, opaque region selected by a future fill tool."""
    if width <= 0 or height <= 0 or len(palette_map) != width * height:
        raise ValueError("invalid palette map dimensions")
    if x < 0 or x >= width or y < 0 or y >= height:
        raise ValueError("fill position is outside the frame")
    target = palette_map[y * width + x]
    if target == 0:
        return set()
    pending = [(x, y)]
    visited = {(x, y)}
    while pending:
        px, py = pending.pop()
        for nx, ny in ((px - 1, py), (px + 1, py), (px, py - 1), (px, py + 1)):
            if (nx, ny) in visited or nx < 0 or nx >= width or ny < 0 or ny >= height:
                continue
            if palette_map[ny * width + nx] == target:
                visited.add((nx, ny))
                pending.append((nx, ny))
    return visited


def load_palette_map(path: Path) -> tuple[int, int, list[int]]:
    data = path.read_bytes()
    if len(data) < 12 or data[:8] != b"MQ3PAL01":
        raise ValueError(f"{path}: invalid palette map")
    width, height = struct.unpack_from("<HH", data, 8)
    if width == 0 or height == 0 or len(data) != 12 + width * height * 2:
        raise ValueError(f"{path}: invalid palette map dimensions")
    return width, height, list(struct.unpack_from(f"<{width * height}H", data, 12))


def fill_preview(image, palette_map: list[int], x: int, y: int,
                 rgb: tuple[int, int, int], scope: str = "region"):
    """Apply a local preview of a bucket fill, quantized to GBA RGB555."""
    if image.mode != "RGBA" or len(palette_map) != image.width * image.height:
        raise ValueError("image and palette map do not match")
    if scope not in ("region", "palette"):
        raise ValueError("scope must be region or palette")
    if len(rgb) != 3 or any(not isinstance(channel, int) or channel < 0 or channel > 255 for channel in rgb):
        raise ValueError("RGB channels must be between 0 and 255")
    selected = flood_palette_region(palette_map, image.width, image.height, x, y)
    if scope == "palette" and selected:
        target = palette_map[y * image.width + x]
        selected = {(px, py) for py in range(image.height) for px in range(image.width)
                    if palette_map[py * image.width + px] == target}
    channels = tuple((channel * 31 + 127) // 255 for channel in rgb)
    gba_color = channels[0] | (channels[1] << 5) | (channels[2] << 10)
    output = image.copy()
    pixels = output.load()
    for px, py in selected:
        pixels[px, py] = tuple((channel << 3) | (channel >> 2) for channel in channels) + (255,)
    return output, selected, gba_color


def compare_reference_bmp(capture: Path, bitmap: Path,
                          region: tuple[int, int, int, int],
                          selected: set[int] | None = None,
                          palette_banks: set[int] | None = None) -> tuple[int, int]:
    """Compare visible selected OBJ pixels to the paired F8 framebuffer sheet."""
    from PIL import Image

    sheet = Image.open(bitmap).convert("RGB")
    if sheet.width != SCREEN_WIDTH * 10:
        raise ValueError(f"{bitmap}: expected a 10-column F8 sheet")
    checked = mismatches = 0
    rx, ry, width, height = region
    frame_count = 0
    for frame, snapshot in read_capture(capture):
        frame_count += 1
        if (frame // 10 + 1) * SCREEN_HEIGHT > sheet.height:
            raise ValueError(f"{bitmap}: fewer frames than {capture}")
        chosen, _, chosen_map = render_region(snapshot, region, selected, palette_banks)
        all_objects, _, all_map = render_region(snapshot, region)
        reference = sheet.crop(((frame % 10) * SCREEN_WIDTH + rx,
                                (frame // 10) * SCREEN_HEIGHT + ry,
                                (frame % 10) * SCREEN_WIDTH + rx + width,
                                (frame // 10) * SCREEN_HEIGHT + ry + height))
        chosen_pixels, all_pixels, reference_pixels = chosen.load(), all_objects.load(), reference.load()
        for y in range(height):
            for x in range(width):
                position = y * width + x
                pixel = chosen_pixels[x, y]
                if (pixel[3] and chosen_map[position] == all_map[position] and
                        pixel == all_pixels[x, y]):
                    checked += 1
                    mismatches += pixel[:3] != reference_pixels[x, y]
    if sheet.height != ((frame_count + 9) // 10) * SCREEN_HEIGHT:
        raise ValueError(f"{bitmap}: frame sheet height does not match {capture}")
    return checked, mismatches


def ensure_private_output(output: Path) -> None:
    repository = Path(__file__).resolve().parents[1]
    try:
        relative = output.resolve().relative_to(repository)
    except ValueError:
        pass
    else:
        if not relative.parts or not relative.parts[0].startswith("build-"):
            raise ValueError("game graphics inside the repository must stay under an ignored build-* directory")


def catalog(captures: list[Path], output: Path, region: tuple[int, int, int, int],
            selected: set[int] | None, character: str, form: str,
            palette_banks: set[int] | None = None) -> dict:
    ensure_private_output(output)
    if output.exists() and any(output.iterdir()):
        raise ValueError(f"{output}: output directory must be empty")
    output.mkdir(parents=True, exist_ok=True)
    unique: dict[str, dict] = {}
    poses: dict[str, dict] = {}
    observations = []
    for capture in captures:
        for number, snapshot in read_capture(capture):
            image, objects, palette_map = render_region(snapshot, region, selected,
                                                        palette_banks)
            bounds = image.getbbox()
            if bounds is None:
                continue
            left, top, right, bottom = bounds
            palette_map = [palette_map[row * image.width + column]
                           for row in range(top, bottom) for column in range(left, right)]
            image = image.crop(bounds)
            palette_bytes = struct.pack(f"<{len(palette_map)}H", *palette_map)
            pose_digest = hashlib.sha256(struct.pack("<II", *image.size) +
                                         palette_bytes).hexdigest()
            if pose_digest not in poses:
                poses[pose_digest] = {"id": f"pose-{len(poses) + 1:04}",
                                      "sha256_palette_map": pose_digest,
                                      "palette_variants": [], "last_observed": ""}
            digest = hashlib.sha256(struct.pack("<II", *image.size) + image.tobytes() +
                                    palette_bytes).hexdigest()
            if digest not in unique:
                name = f"frame-{len(unique) + 1:04}.png"
                map_name = f"frame-{len(unique) + 1:04}.palmap"
                image.save(output / name)
                (output / map_name).write_bytes(b"MQ3PAL01" + struct.pack("<HH", *image.size) +
                                                palette_bytes)
                unique[digest] = {"file": name, "width": image.width, "height": image.height,
                                  "palette_map": map_name, "pose": poses[pose_digest]["id"],
                                  "sha256_pixels_and_palette": digest}
                poses[pose_digest]["palette_variants"].append(name)
            poses[pose_digest]["last_observed"] = unique[digest]["file"]
            observations.append({"capture": capture.name, "frame": number,
                                 "image": unique[digest]["file"],
                                 "pose": poses[pose_digest]["id"], "objects": objects})
    result = {"format": 1, "character": character, "form": form,
              "region": list(region), "poses": list(poses.values()),
              "frames": list(unique.values()),
              "observations": observations}
    (output / "manifest.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return result


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path, help="local F8 MQ3VID04 files")
    parser.add_argument("--out", type=Path, help="private, empty output directory")
    parser.add_argument("--region", nargs=4, required=True, type=int, metavar=("X", "Y", "W", "H"))
    parser.add_argument("--objects", type=int, nargs="*", help="optional OAM slots, 0 to 127")
    parser.add_argument("--palette-banks", type=int, nargs="*", help="optional OBJ palette banks, 0 to 15")
    parser.add_argument("--character", choices=("Mickey", "Donald"))
    parser.add_argument("--form", choices=("base", "armor1", "armor2", "armor3", "unclassified"))
    parser.add_argument("--inspect", action="store_true", help="list visible OBJ slots in the first capture frame")
    parser.add_argument("--reference-bmp", type=Path, help="compare selected OBJ pixels to the paired F8 bitmap")
    parser.add_argument("--require-exact", action="store_true", help="fail if the reference comparison differs")
    args = parser.parse_args()
    x, y, width, height = args.region
    if x < 0 or y < 0 or width <= 0 or height <= 0 or x + width > SCREEN_WIDTH or y + height > SCREEN_HEIGHT:
        parser.error("region must fit inside the 240 x 160 screen")
    if args.objects is not None and any(number < 0 or number >= 128 for number in args.objects):
        parser.error("OBJ slots must be between 0 and 127")
    if args.palette_banks is not None and any(bank < 0 or bank >= 16 for bank in args.palette_banks):
        parser.error("OBJ palette banks must be between 0 and 15")
    if args.inspect:
        try:
            _, snapshot = next(read_capture(args.captures[0]))
        except StopIteration:
            parser.error("capture has no frames")
        print("OBJ   X   Y   W   H  tile  palette  depth")
        for number in range(128):
            if args.objects is not None and number not in args.objects:
                continue
            info = object_info(snapshot, number)
            if info is None:
                continue
            bank = 0 if info["color256"] else info["attr2"] >> 12
            if args.palette_banks is not None and bank not in args.palette_banks:
                continue
            if not any(object_pixels(snapshot, info, (x, y, width, height))):
                continue
            print(f"{number:3} {info['x']:3} {info['y']:3} {info['width']:3} {info['height']:3}"
                  f" {info['attr2'] & 1023:4} {bank:8}"
                  f" {8 if info['color256'] else 4:5}bpp")
        return
    if args.reference_bmp is not None:
        if len(args.captures) != 1:
            parser.error("compare one capture and one paired bitmap at a time")
        checked, mismatches = compare_reference_bmp(
            args.captures[0], args.reference_bmp, (x, y, width, height),
            set(args.objects) if args.objects is not None else None,
            set(args.palette_banks) if args.palette_banks is not None else None)
        print(f"{checked} visible selected OBJ pixels; {mismatches} RGB mismatches")
        if args.require_exact and mismatches:
            raise SystemExit(1)
        return
    if args.require_exact:
        parser.error("--require-exact requires --reference-bmp")
    if args.out is None or args.character is None or args.form is None:
        parser.error("--out, --character and --form are required when exporting")
    result = catalog(args.captures, args.out, (x, y, width, height),
                     set(args.objects) if args.objects is not None else None,
                     args.character, args.form,
                     set(args.palette_banks) if args.palette_banks is not None else None)
    print(f"{len(result['poses'])} poses, {len(result['frames'])} color variants "
          f"in {len(result['observations'])} observations")
    print(args.out / "manifest.json")


if __name__ == "__main__":
    main()
