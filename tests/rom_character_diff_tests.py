"""Synthetic paired graphics and OAM layout comparison."""

import struct
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from character_frames import RECORD_SIZE, Snapshot
from rom_character_diff import match_snapshot, verify_capture
from rom_character_preview import make_pose_snapshot


class CharacterDiffTests(unittest.TestCase):
    def make_case(self, clipped=False):
        rom = bytearray(512)
        rom[104:136] = bytes(range(32))
        rom[136:168] = bytes(range(32, 64))
        rom[300] = 1
        rom[301] = 2
        rom[302:306] = bytes((0, 236 if clipped else 10, 0, 0))
        rom[306:310] = bytes((0, 4, 2, 0))
        bank = {"bank_offset": 100, "boundaries": [0, 32, 64],
                "graphic_pairs": 1}
        form = {"animations": [{"poses": [{"graphic_pair": 0,
                                            "descriptor_offset": 300}]}]}
        vram = bytearray(98304)
        vram[0x10000:0x10020] = rom[104:136]
        vram[0x10400:0x10420] = rom[136:168]
        oam = bytearray(1024)
        if not clipped:
            struct.pack_into("<HHH", oam, 7 * 8, 10, 100, 0)
            struct.pack_into("<HHH", oam, 8 * 8, 4, 100, 2)
        else:
            struct.pack_into("<HHH", oam, 7 * 8, 4, 100, 2)
        snapshot = Snapshot(bytes(224), bytes(oam), bytes(1024), bytes(vram))
        return bytes(rom), bank, form, snapshot

    def test_matches_two_objects_in_oam_order(self):
        rom, bank, form, snapshot = self.make_case()
        self.assertEqual(match_snapshot(rom, bank, form, snapshot).descriptors, (300,))

    def test_matches_object_culled_above_screen(self):
        rom, bank, form, snapshot = self.make_case(clipped=True)
        self.assertEqual(match_snapshot(rom, bank, form, snapshot).descriptors, (300,))

    def test_matches_mirror_and_shared_palette_priority_base(self):
        rom, bank, form, snapshot = self.make_case()
        changed = bytearray(rom)
        changed[306] = 8
        oam = bytearray(snapshot.oam)
        struct.pack_into("<HHH", oam, 7 * 8, 10, 0x1000 | 112, 0x1400)
        struct.pack_into("<HHH", oam, 8 * 8, 4, 0x1000 | 104, 0x1402)
        mirrored = Snapshot(snapshot.registers, bytes(oam), snapshot.palette,
                            snapshot.vram)
        result = match_snapshot(bytes(changed), bank, form, mirrored)
        self.assertEqual(result.descriptors, (300,))
        self.assertTrue(result.placements[0].mirrored)
        self.assertEqual(result.placements[0].origin_x, 120)
        self.assertEqual(result.placements[0].attr2_base, 0x1400)

    def test_rejects_wrong_graphics_or_layout(self):
        rom, bank, form, snapshot = self.make_case()
        vram = bytearray(snapshot.vram)
        vram[0x10400] ^= 1
        broken = Snapshot(snapshot.registers, snapshot.oam, snapshot.palette, bytes(vram))
        self.assertIsNone(match_snapshot(rom, bank, form, broken).graphic_pair)
        oam = bytearray(snapshot.oam)
        struct.pack_into("<H", oam, 8 * 8 + 4, 3)
        broken = Snapshot(snapshot.registers, bytes(oam), snapshot.palette, snapshot.vram)
        self.assertEqual(match_snapshot(rom, bank, form, broken).descriptors, ())
        oam = bytearray(snapshot.oam)
        struct.pack_into("<H", oam, 8 * 8 + 2, 101)
        broken = Snapshot(snapshot.registers, bytes(oam), snapshot.palette, snapshot.vram)
        self.assertEqual(match_snapshot(rom, bank, form, broken).descriptors, ())

    def test_stateful_capture_detects_corrupted_retained_tile(self):
        rom = bytearray(512)
        rom[104:168] = bytes([0x11] * 32 + [0x22] * 32)
        rom[168:232] = bytes([0x33] * 32 + [0x44] * 32)
        rom[232:264] = bytes([0x55] * 32)
        rom[264:296] = bytes([0x66] * 32)
        rom[300:306] = bytes((1, 0x81, 0, 0, 0, 0))
        bank = {"bank_offset": 100, "boundaries": [0, 64, 128, 160, 192],
                "graphic_pairs": 2}
        form = {"animations": [{"poses": [
            {"graphic_pair": 0, "descriptor_offset": 300},
            {"graphic_pair": 1, "descriptor_offset": 300}]}]}
        palette = bytearray(1024)
        for index in range(1, 7):
            struct.pack_into("<H", palette, 512 + index * 2, index)
        first = make_pose_snapshot(bytes(rom), bank, 300, 0, bytes(palette), 0, 0)
        second = make_pose_snapshot(bytes(rom), bank, 300, 1, bytes(palette),
                                    0, 0, preceding_pairs=(0,))

        def record(snapshot):
            body = (bytes(14) + snapshot.registers + snapshot.oam +
                    snapshot.palette + snapshot.vram)
            return body + bytes(RECORD_SIZE - len(body))

        with TemporaryDirectory() as temporary:
            capture = Path(temporary) / "synthetic.bin"
            capture.write_bytes(b"MQ3VID04" + struct.pack("<I", 2) +
                                record(first) + record(second))
            result = verify_capture(bytes(rom), bank, form, capture, True, True)
            self.assertEqual(result["exact_oam_attributes"], 2)
            self.assertEqual(result["vram_bytes_checked"], 2048)
            self.assertEqual(result["vram_bytes_different"], 0)
            self.assertEqual(result["obj_pixels_different"], 0)
            corrupted = bytearray(second.vram)
            corrupted[0x10000 + 32] ^= 0x10
            bad = Snapshot(second.registers, second.oam, second.palette,
                           bytes(corrupted))
            capture.write_bytes(b"MQ3VID04" + struct.pack("<I", 2) +
                                record(first) + record(bad))
            result = verify_capture(bytes(rom), bank, form, capture, True, True)
            self.assertGreater(result["vram_bytes_different"], 0)
            self.assertGreater(result["obj_pixels_different"], 0)


if __name__ == "__main__":
    unittest.main()
