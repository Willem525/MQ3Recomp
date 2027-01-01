import struct
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from character_frames import RECORD_SIZE
from rom_character_banks import (Bank, FrameIndex, candidate_banks, frame_indices,
                                 pointer_tables, referenced_rom_offsets, verify_paired_capture)


class CharacterBankTests(unittest.TestCase):
    def test_length_bounded_banks_and_pointer_table(self):
        rom = bytearray(2048)
        banks = (256, 512, 768)
        for offset in banks:
            struct.pack_into("<I", rom, offset, 192)
            struct.pack_into("<I", rom, 64 + banks.index(offset) * 4, 0x08000000 + offset)
        hits = {260, 292, 324, 516, 548, 580, 772, 804, 836}
        ranked = candidate_banks(bytes(rom), referenced_rom_offsets(rom), hits)
        self.assertEqual({bank.offset for bank in ranked}, set(banks))
        self.assertIn((64, 3), pointer_tables(rom, set(banks), width=3))

    def test_rejects_truncated_or_unreferenced_bank(self):
        rom = bytearray(512)
        struct.pack_into("<I", rom, 256, 0x40000)
        self.assertEqual(candidate_banks(rom, referenced_rom_offsets(rom), {260, 280, 300}), [])

    def test_frame_boundaries_include_empty_block_and_match_observations(self):
        rom = bytearray(512)
        boundaries = (0, 32, 64, 64, 96, 128, 160, 192, 224, 256)
        struct.pack_into(f"<{len(boundaries) + 1}H", rom, 100, *boundaries, 0)
        matches = frame_indices(bytes(rom), 256, {0, 64, 224})
        self.assertEqual(len(matches), 1)
        self.assertEqual(matches[0].boundaries, boundaries)
        self.assertEqual(matches[0].frames, 9)
        self.assertEqual(matches[0].empty_frames, 1)
        self.assertEqual(frame_indices(bytes(rom), 256, {33}), [])

    def test_pair_verification_checks_both_obj_destinations(self):
        rom = bytearray(1024)
        bank = Bank(256, 384, 0, 0)
        boundaries = (0, 128, 192, 320, 384)
        index = FrameIndex(0, boundaries)
        struct.pack_into("<I", rom, bank.offset, bank.size)
        first = bytes(range(128))
        second = bytes(range(64))
        rom[bank.offset + 4:bank.offset + 132] = first
        rom[bank.offset + 132:bank.offset + 196] = second

        def record(corrupt: bool) -> bytes:
            vram = bytearray(98304)
            vram[0x10000:0x10080] = first
            vram[0x10400:0x10440] = second
            if corrupt:
                vram[0x10400] ^= 1
            data = struct.pack("<QHHBB", 0, 0, 0, 0, 0) + bytes(224 + 1024 + 1024) + vram
            return data + bytes(RECORD_SIZE - len(data))

        with TemporaryDirectory() as temporary:
            capture = Path(temporary) / "synthetic.bin"
            capture.write_bytes(b"MQ3VID04" + struct.pack("<I", 2) + record(False) + record(True))
            result = verify_paired_capture(bytes(rom), bank, index, capture)
        self.assertEqual((result.exact, result.total), (1, 2))
        self.assertEqual(result.issues, ((1, "second OBJ block differs"),))
        self.assertEqual(index.graphic_pairs, 2)


if __name__ == "__main__":
    unittest.main()
