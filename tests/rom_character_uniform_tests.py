"""Synthetic bank-scoped uniform-color profile checks."""

import hashlib
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from character_frames import tile_hash
from rom_character_uniform import (audit_visible_pixels, bank_palette_pixels,
                                   palette_changes_from_profile,
                                   uniform_bank_profile, uniform_section_catalog)


class UniformBankTests(unittest.TestCase):
    def fixture(self):
        names = ("base", "knight", "climber", "magician")
        tiles = {"base": bytes([0x11] * 32),
                 "knight": bytes([0x22] * 32),
                 "climber": bytes([0x44] * 32),
                 "magician": bytes([0x31] * 32)}
        rom = bytearray()
        entries = []
        for name in names:
            offset = len(rom)
            rom += (32).to_bytes(4, "little") + tiles[name]
            entries.append({"label": "mickey_" + name, "bank_offset": offset,
                            "bank_size": 32, "boundaries": [0, 32]})
        digest = hashlib.sha256(rom).hexdigest()
        graphics = {"format": 1, "rom_sha256": digest, "entries": entries}
        catalog = {"format": 1, "character": "Mickey", "rom_sha256": digest,
                   "fingerprint_source": "rom_banks", "tile_count": 64,
                   "forms": {name: {"unique_tile_hashes": [f"{tile_hash(tiles[name]):016x}"]}
                             for name in names}}
        return bytes(rom), graphics, catalog

    def test_color_rule_covers_only_selected_raw_nibbles(self):
        rom, graphics, catalog = self.fixture()
        bank = graphics["entries"][-1]
        selected = bank_palette_pixels(rom, bank, {1})
        self.assertEqual({pixel for _, pixel in selected}, set(range(0, 64, 2)))
        content, stats = uniform_bank_profile(rom, graphics, catalog,
                                              "magician", {1}, 0x03E0)
        self.assertEqual(stats, {"source_pixels": 32, "tile_rules": 1,
                                 "preserved_palette_edits": 0,
                                 "preserved_sector_edits": 0})
        self.assertEqual(content[:8], b"MQ3MCL02")
        offset = 40
        for form in ("base", "knight", "climber", "magician"):
            count, = struct.unpack_from("<H", content, offset)
            self.assertEqual(count, 1)
            offset += 2 + 8 * count + 2 + 32
            rules, = struct.unpack_from("<H", content, offset)
            offset += 2
            self.assertEqual(rules, int(form == "magician"))
            if rules:
                fingerprint, mask, color = struct.unpack_from("<QQH", content, offset)
                self.assertEqual(fingerprint, tile_hash(bytes([0x31] * 32)))
                self.assertEqual(mask, sum(1 << pixel for pixel in range(0, 64, 2)))
                self.assertEqual(color, 0x03E0)
                offset += 18
        self.assertEqual(offset, len(content))

    def test_rejects_stale_catalog_and_transparency(self):
        rom, graphics, catalog = self.fixture()
        with self.assertRaisesRegex(ValueError, "raw 4bpp"):
            bank_palette_pixels(rom, graphics["entries"][-1], {0})
        stale = dict(catalog)
        stale["fingerprint_source"] = "captures"
        with self.assertRaisesRegex(ValueError, "matching ROM"):
            uniform_bank_profile(rom, graphics, stale, "magician", {1}, 0)

    def test_preserves_existing_palette_edits_without_old_fingerprints(self):
        rom, graphics, catalog = self.fixture()
        old = bytearray(b"MQ3MCL01" + bytes.fromhex(catalog["rom_sha256"]))
        for form in ("base", "knight", "climber", "magician"):
            old += struct.pack("<HQ", 1, 5)
            colors = [0] * 16
            mask = 0
            if form == "knight":
                mask = 1 << 5
                colors[5] = 0x1234
            old += struct.pack("<H16H", mask, *colors)
        changes = palette_changes_from_profile(bytes(old), catalog["rom_sha256"])
        self.assertEqual(changes, {("knight", 5): 0x1234})
        content, stats = uniform_bank_profile(rom, graphics, catalog, "magician",
                                              {1}, 0x03E0, bytes(old))
        self.assertEqual(stats["preserved_palette_edits"], 1)
        offset = 40
        for form in ("base", "knight", "climber", "magician"):
            count, = struct.unpack_from("<H", content, offset)
            offset += 2 + 8 * count
            mask, *colors = struct.unpack_from("<H16H", content, offset)
            offset += 34
            self.assertEqual(mask, 1 << 5 if form == "knight" else 0)
            if form == "knight":
                self.assertEqual(colors[5], 0x1234)
            rules, = struct.unpack_from("<H", content, offset)
            offset += 2 + rules * 18
        self.assertEqual(offset, len(content))
        self.assertNotIn(struct.pack("<Q", 5), content[42:50])
        bad_hash = bytearray(old)
        bad_hash[8] ^= 1
        with self.assertRaisesRegex(ValueError, "does not match"):
            palette_changes_from_profile(bad_hash, catalog["rom_sha256"])
        with self.assertRaisesRegex(ValueError, "does not match"):
            palette_changes_from_profile(content, catalog["rom_sha256"])

    def test_audit_rejects_same_color_on_another_object_and_spares_cape(self):
        key = (0x1234, 10)
        sources = [(0x1234, 10, False), (0x1234, 11, False),
                   (0x1234, 10, False), (0x1234, 10, False)]
        objects = [4, 4, 9, 4]
        indices = [2, 5, 2, 5]
        counts = audit_visible_pixels(sources, objects, indices, {4}, {key}, {1})
        self.assertEqual(counts["targeted_pixels_actor"], 1)
        self.assertEqual(counts["targeted_pixels_outside"], 1)
        self.assertEqual(counts["actor_pixels_uncovered"], 0)
        self.assertEqual(sum(counts.values()), 2)
        sources.append((0x1234, 12, False))
        objects.append(4)
        indices.append(2)
        counts = audit_visible_pixels(sources, objects, indices, {4}, {key}, {1})
        self.assertEqual(counts["actor_pixels_uncovered"], 1)

    def test_private_section_catalog_keeps_only_selected_source_pixels(self):
        rom, graphics, _ = self.fixture()
        catalog = uniform_section_catalog(rom, graphics, "magician", "Outfit",
                                          {1})
        self.assertEqual(catalog["format"], 1)
        self.assertEqual(catalog["sections"][0]["preview_palette_indices"], [1])
        rules = catalog["sections"][0]["rules"]
        self.assertEqual(len(rules), 1)
        self.assertEqual(int(rules[0]["pixel_mask"], 16),
                         sum(1 << pixel for pixel in range(0, 64, 2)))
        with self.assertRaisesRegex(ValueError, "section name"):
            uniform_section_catalog(rom, graphics, "magician", "\n", {1})


if __name__ == "__main__":
    unittest.main()
