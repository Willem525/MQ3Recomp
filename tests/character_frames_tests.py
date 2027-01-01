"""Synthetic GBA OBJ cases for the local character frame cataloger."""

from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from character_frames import (RECORD_SIZE, Snapshot, catalog, compare_reference_bmp,
                              fill_preview, flood_palette_region, load_palette_map,
                              read_capture, render_region)


def sample_snapshot(x: int, flipped: bool = False) -> Snapshot:
    registers = bytearray(224)
    registers[0] = 0x10  # one-dimensional OBJ mapping
    oam = bytearray(1024)
    for object_number in range(128):
        struct.pack_into("<H", oam, object_number * 8, 0x0200)  # disabled
    struct.pack_into("<HHH", oam, 0, 20, x | (0x1000 if flipped else 0), 0)
    palette = bytearray(1024)
    struct.pack_into("<HH", palette, 514, 0x001F, 0x03E0)  # red, green
    vram = bytearray(98304)
    # Left half red, right half green; the remaining rows are transparent.
    vram[0x10000:0x10004] = bytes((0x11, 0x11, 0x22, 0x22))
    return Snapshot(bytes(registers), bytes(oam), bytes(palette), bytes(vram))


def record(snapshot: Snapshot) -> bytes:
    prefix = struct.pack("<QHHBB", 0, 0, 0, 0, 0)
    data = prefix + snapshot.registers + snapshot.oam + snapshot.palette + snapshot.vram
    return data + bytes(RECORD_SIZE - len(data))


class CharacterFramesTests(unittest.TestCase):
    def test_extracts_palette_and_flip_without_background(self):
        image, objects, palette_map = render_region(sample_snapshot(10), (8, 18, 12, 8), {0})
        self.assertEqual(objects, [0])
        self.assertEqual(image.getpixel((2, 2)), (255, 0, 0, 255))
        self.assertEqual(image.getpixel((6, 2)), (0, 255, 0, 255))
        self.assertEqual(image.getpixel((2, 3)), (0, 0, 0, 0))
        self.assertEqual(palette_map[2 * 12 + 2], 2)  # OBJ palette index 1, shifted by one
        self.assertEqual(palette_map[2 * 12 + 6], 3)
        self.assertEqual(palette_map[3 * 12 + 2], 0)
        flipped, _, _ = render_region(sample_snapshot(10, True), (8, 18, 12, 8), {0})
        self.assertEqual(flipped.getpixel((2, 2)), (0, 255, 0, 255))
        self.assertEqual(flipped.getpixel((9, 2)), (255, 0, 0, 255))

    def test_catalog_deduplicates_moving_frames(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            capture = root / "synthetic.bin"
            capture.write_bytes(b"MQ3VID04" + struct.pack("<I", 2) +
                                record(sample_snapshot(10)) + record(sample_snapshot(12)))
            result = catalog([capture], root / "out", (8, 18, 16, 8), {0}, "Mickey", "base")
            self.assertEqual(len(result["frames"]), 1)
            self.assertEqual(len(result["poses"]), 1)
            self.assertEqual(len(result["observations"]), 2)
            self.assertEqual(result["observations"][0]["image"],
                             result["observations"][1]["image"])
            self.assertTrue((root / "out" / "frame-0001.png").is_file())
            palette_map = (root / "out" / "frame-0001.palmap").read_bytes()
            self.assertEqual(palette_map[:12], b"MQ3PAL01" + struct.pack("<HH", 8, 1))
            self.assertEqual(struct.unpack("<8H", palette_map[12:]), (2, 2, 2, 2, 3, 3, 3, 3))
            self.assertEqual(load_palette_map(root / "out" / "frame-0001.palmap"),
                             (8, 1, [2, 2, 2, 2, 3, 3, 3, 3]))

    def test_identical_colors_with_different_indices_stay_separate(self):
        first = sample_snapshot(10)
        vram = bytearray(first.vram)
        vram[0x10000:0x10004] = bytes((0x22, 0x22, 0x22, 0x22))
        palette = bytearray(first.palette)
        struct.pack_into("<H", palette, 516, 0x001F)
        second = Snapshot(first.registers, first.oam, bytes(palette), bytes(vram))
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            capture = root / "synthetic.bin"
            capture.write_bytes(b"MQ3VID04" + struct.pack("<I", 2) +
                                record(first) + record(second))
            result = catalog([capture], root / "out", (8, 18, 12, 8), {0}, "Donald", "base")
            self.assertEqual(len(result["frames"]), 2)
            self.assertEqual(len(result["poses"]), 2)

    def test_palette_fade_is_one_pose_with_two_color_variants(self):
        first = sample_snapshot(10)
        palette = bytearray(first.palette)
        struct.pack_into("<H", palette, 514, 0x000F)
        second = Snapshot(first.registers, first.oam, bytes(palette), first.vram)
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            capture = root / "synthetic.bin"
            capture.write_bytes(b"MQ3VID04" + struct.pack("<I", 2) +
                                record(first) + record(second))
            result = catalog([capture], root / "out", (8, 18, 12, 8), {0}, "Mickey", "base")
            self.assertEqual(len(result["poses"]), 1)
            self.assertEqual(len(result["frames"]), 2)
            self.assertEqual(len(result["poses"][0]["palette_variants"]), 2)

    def test_rejects_truncated_capture(self):
        with TemporaryDirectory() as temporary:
            capture = Path(temporary) / "short.bin"
            capture.write_bytes(b"MQ3VID04" + struct.pack("<I", 1) + bytes(10))
            with self.assertRaisesRegex(ValueError, "truncated frame"):
                list(read_capture(capture))

    def test_bucket_selects_only_connected_matching_indices(self):
        palette_map = [2, 2, 0, 2,
                       2, 3, 0, 2,
                       0, 3, 2, 2]
        self.assertEqual(flood_palette_region(palette_map, 4, 3, 0, 0),
                         {(0, 0), (1, 0), (0, 1)})
        self.assertEqual(flood_palette_region(palette_map, 4, 3, 3, 0),
                         {(3, 0), (3, 1), (3, 2), (2, 2)})
        self.assertEqual(flood_palette_region(palette_map, 4, 3, 2, 0), set())

    def test_palette_bank_filter_excludes_other_objects(self):
        snapshot = sample_snapshot(10)
        included, objects, _ = render_region(snapshot, (8, 18, 12, 8), {0}, {0})
        excluded, absent, _ = render_region(snapshot, (8, 18, 12, 8), {0}, {1})
        self.assertEqual(objects, [0])
        self.assertIsNotNone(included.getbbox())
        self.assertEqual(absent, [])
        self.assertIsNone(excluded.getbbox())

    def test_source_map_distinguishes_same_palette_color_by_tile(self):
        original = sample_snapshot(10)
        oam = bytearray(original.oam)
        struct.pack_into("<HHH", oam, 8, 20, 30, 1)
        struct.pack_into("<HHH", oam, 16, 20, 50, 0)
        vram = bytearray(original.vram)
        vram[0x10020:0x10024] = bytes((0x11, 0x11, 0x11, 0x12))
        snapshot = Snapshot(original.registers, bytes(oam), original.palette,
                            bytes(vram))
        sources = [None] * (48 * 8)
        locations = [None] * (48 * 8)
        objects_by_pixel = [None] * (48 * 8)
        _, objects, palette_map = render_region(snapshot, (10, 20, 48, 8),
                                                 source_map=sources,
                                                 location_map=locations,
                                                 object_map=objects_by_pixel)
        self.assertEqual(objects, [0, 1, 2])
        self.assertEqual((palette_map[0], palette_map[20], palette_map[40]),
                         (2, 2, 2))
        self.assertNotEqual(sources[0], sources[20])
        self.assertEqual(sources[0], sources[40])
        self.assertEqual(locations[0], (0, 0, False))
        self.assertEqual(locations[20], (1, 0, False))
        self.assertEqual(locations[40], locations[0])
        self.assertEqual((objects_by_pixel[0], objects_by_pixel[20],
                          objects_by_pixel[40]), (0, 1, 2))
        self.assertEqual(len(flood_palette_region(palette_map, 48, 8, 0, 0)), 4)
        with self.assertRaisesRegex(ValueError, "source map dimensions"):
            render_region(snapshot, (10, 20, 48, 8), source_map=[])
        with self.assertRaisesRegex(ValueError, "location map dimensions"):
            render_region(snapshot, (10, 20, 48, 8), location_map=[])
        with self.assertRaisesRegex(ValueError, "object map dimensions"):
            render_region(snapshot, (10, 20, 48, 8), object_map=[])

    def test_fill_preview_respects_component_and_gba_color_depth(self):
        from PIL import Image

        image = Image.new("RGBA", (4, 2), (0, 0, 0, 0))
        palette_map = [2, 2, 0, 2, 2, 3, 0, 2]
        for y in range(2):
            for x in range(4):
                if palette_map[y * 4 + x]:
                    image.putpixel((x, y), (255, 255, 255, 255))
        region, selected, color = fill_preview(image, palette_map, 0, 0, (128, 0, 255))
        self.assertEqual(selected, {(0, 0), (1, 0), (0, 1)})
        self.assertEqual(color, 16 | (31 << 10))
        self.assertEqual(region.getpixel((0, 0)), (132, 0, 255, 255))
        self.assertEqual(region.getpixel((3, 0)), (255, 255, 255, 255))
        entire, selected, _ = fill_preview(image, palette_map, 0, 0, (128, 0, 255), "palette")
        self.assertIn((3, 0), selected)
        self.assertEqual(entire.getpixel((3, 0)), (132, 0, 255, 255))

    def test_differential_compares_only_visible_obj_pixels(self):
        from PIL import Image

        snapshot = sample_snapshot(10)
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            capture = root / "synthetic.bin"
            bitmap = root / "synthetic.bmp"
            capture.write_bytes(b"MQ3VID04" + struct.pack("<I", 1) + record(snapshot))
            image = Image.new("RGB", (2400, 160), "black")
            image.paste((255, 0, 0), (10, 20, 14, 21))
            image.paste((0, 255, 0), (14, 20, 18, 21))
            image.save(bitmap)
            self.assertEqual(compare_reference_bmp(capture, bitmap, (8, 18, 12, 8), {0}),
                             (8, 0))
            image.putpixel((10, 20), (0, 0, 0))
            image.save(bitmap)
            self.assertEqual(compare_reference_bmp(capture, bitmap, (8, 18, 12, 8), {0}),
                             (8, 1))


if __name__ == "__main__":
    unittest.main()
