"""Synthetic checks for conservative retained OBJ tile bounds."""

import unittest

from rom_character_retained_envelope import (
    audit_captured_tiles, count_envelope, retained_tile_variants,
)


class RetainedEnvelopeTests(unittest.TestCase):
    def test_collects_each_pair_write_without_state_product(self):
        bank = {"bank_offset": 0, "graphic_pairs": 2,
                "boundaries": [0, 32, 32, 64, 96]}
        rom = bytes(4) + bytes([1]) * 32 + bytes([2]) * 32 + bytes([3]) * 32
        variants = retained_tile_variants(rom, [bank], {0, 32})
        self.assertEqual(variants[0], {bytes(32), bytes([1]) * 32,
                                       bytes([2]) * 32})
        self.assertEqual(variants[32], {bytes(32), bytes([3]) * 32})
        self.assertEqual(count_envelope(variants), {
            "retained_tiles": 2, "minimum_variants_per_tile": 2,
            "maximum_variants_per_tile": 3,
            "tile_content_variants_total": 5, "zero_content_tiles": 2})

    def test_rejects_invalid_physical_tile(self):
        with self.assertRaisesRegex(ValueError, "invalid banks"):
            retained_tile_variants(b"", [{"graphic_pairs": 0}], {64})

    def test_capture_audit_counts_unknown_tile_content(self):
        class Snapshot:
            def __init__(self, tile):
                vram = bytearray(0x10800)
                vram[0x10000:0x10020] = tile
                self.vram = bytes(vram)

        variants = {0: {bytes(32), bytes([1]) * 32}}
        self.assertEqual(audit_captured_tiles(
            variants, [Snapshot(bytes([1]) * 32), Snapshot(bytes([2]) * 32)]),
            {"frames": 2, "matched_form_frames": 2, "tile_samples": 2,
             "outside_known_copy_envelope": 1})
        self.assertEqual(audit_captured_tiles(
            variants, [Snapshot(bytes([1]) * 32), Snapshot(bytes([2]) * 32)],
            lambda snapshot: snapshot.vram[0x10000] == 1),
            {"frames": 2, "matched_form_frames": 1, "tile_samples": 1,
             "outside_known_copy_envelope": 0})


if __name__ == "__main__":
    unittest.main()
