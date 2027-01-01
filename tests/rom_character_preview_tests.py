"""Synthetic 2D GBA OBJ copy and rendering case."""

import struct
import sys
from pathlib import Path
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from character_frames import render_region
from rom_character_preview import make_pose_snapshot, pose_history


class CharacterPreviewTests(unittest.TestCase):
    def test_second_graphics_block_is_second_row_of_2d_object(self):
        rom = bytearray(512)
        rom[104:168] = bytes([0x11] * 32 + [0x22] * 32)
        rom[168:232] = bytes([0x33] * 32 + [0x44] * 32)
        rom[300:306] = bytes((1, 0x81, 0, 0, 0, 0))
        bank = {"bank_offset": 100, "boundaries": [0, 64, 128],
                "graphic_pairs": 1}
        palette = bytearray(1024)
        for index, color in enumerate((0x001F, 0x03E0, 0x7C00, 0x7FFF), start=1):
            struct.pack_into("<H", palette, 512 + index * 2, color)
        snapshot = make_pose_snapshot(bytes(rom), bank, 300, 0,
                                      bytes(palette), 0, 0)
        image, objects, _ = render_region(snapshot, (0, 0, 16, 16))
        self.assertEqual(objects, [0])
        self.assertEqual([image.getpixel(point)[:3] for point in
                          ((0, 0), (8, 0), (0, 8), (8, 8))],
                         [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 255)])

    def test_rejects_invalid_pair_and_palette(self):
        rom = bytes(512)
        bank = {"bank_offset": 100, "boundaries": [0, 64, 128],
                "graphic_pairs": 1}
        with self.assertRaisesRegex(ValueError, "invalid graphics pair"):
            make_pose_snapshot(rom, bank, 300, 1, bytes(1024))
        with self.assertRaisesRegex(ValueError, "palette"):
            make_pose_snapshot(rom, bank, 300, 0, bytes(100))

    def test_preview_replays_prior_graphics_and_rejects_missing_history(self):
        rom = bytearray(512)
        rom[104:168] = bytes([0x11] * 32 + [0x22] * 32)
        rom[168:232] = bytes([0x33] * 32 + [0x44] * 32)
        rom[232:264] = bytes([0x55] * 32)
        rom[264:296] = bytes([0x66] * 32)
        rom[300:306] = bytes((1, 0x81, 0, 0, 0, 0))
        bank = {"bank_offset": 100, "boundaries": [0, 64, 128, 160, 192],
                "graphic_pairs": 2}
        with self.assertRaisesRegex(ValueError, "earlier graphics"):
            make_pose_snapshot(bytes(rom), bank, 300, 1, bytes(1024))
        snapshot = make_pose_snapshot(bytes(rom), bank, 300, 1, bytes(1024),
                                      0, 0, preceding_pairs=(0,))
        self.assertEqual(snapshot.vram[0x10000], 0x55)
        self.assertEqual(snapshot.vram[0x10020], 0x22)
        self.assertEqual(snapshot.vram[0x10400], 0x66)
        self.assertEqual(snapshot.vram[0x10420], 0x44)

    def test_pose_history_orders_preceding_and_current_script(self):
        current = {"poses": [{"graphic_pair": 1}, {"graphic_pair": 2}]}
        preceding = {"poses": [{"graphic_pair": 3}, {"graphic_pair": 0}]}
        self.assertEqual(pose_history(current, 1, preceding), (3, 0, 1))
        self.assertEqual(pose_history(current, 0), ())
        with self.assertRaisesRegex(ValueError, "outside animation"):
            pose_history(current, 2)


if __name__ == "__main__":
    unittest.main()
