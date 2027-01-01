"""Synthetic section application and profile preservation checks."""

import hashlib
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from character_forms import profile_edits, sector_profile_bytes
from character_frames import tile_hash
from rom_character_apply_section import apply_section
from rom_character_uniform import uniform_section_catalog


class ApplySectionTests(unittest.TestCase):
    def fixture(self):
        names = ("base", "knight", "climber", "magician")
        tiles = {"base": bytes([0x11] * 32),
                 "knight": bytes([0x22] * 32),
                 "climber": bytes([0x44] * 32),
                 "magician": bytes([0x51] * 32)}
        rom = bytearray()
        entries = []
        for name in names:
            offset = len(rom)
            rom += (32).to_bytes(4, "little") + tiles[name]
            entries.append({"label": "mickey_" + name, "bank_offset": offset,
                            "bank_size": 32})
        digest = hashlib.sha256(rom).hexdigest()
        graphics = {"rom_sha256": digest, "entries": entries}
        catalog = {"format": 1, "character": "Mickey", "rom_sha256": digest,
                   "fingerprint_source": "rom_banks", "tile_count": 64,
                   "forms": {name: {"unique_tile_hashes": [f"{tile_hash(tiles[name]):016x}"]}
                             for name in names}}
        sections = uniform_section_catalog(bytes(rom), graphics, "magician",
                                           "Outfit", {1})
        return catalog, sections, tile_hash(tiles["magician"])

    def test_recolors_only_section_and_preserves_other_edits(self):
        catalog, sections, fingerprint = self.fixture()
        other = {("knight", 0x9999, 4): 0x1111}
        previous = sector_profile_bytes(catalog, other, {("base", 6): 0x1234})
        first, stats = apply_section(catalog, sections, "magician", "Outfit",
                                     0x03E0, previous)
        self.assertEqual(stats, {"section_pixels": 32,
                                 "preserved_palette_edits": 1,
                                 "other_sector_pixels": 1})
        palette, sectors = profile_edits(first, catalog["rom_sha256"])
        self.assertEqual(palette, {("base", 6): 0x1234})
        self.assertEqual(sectors[("knight", 0x9999, 4)], 0x1111)
        self.assertEqual(sectors[("magician", fingerprint, 0)], 0x03E0)
        self.assertNotIn(("magician", fingerprint, 1), sectors)
        second, _ = apply_section(catalog, sections, "magician", "Outfit",
                                  0x001F, first)
        palette2, sectors2 = profile_edits(second, catalog["rom_sha256"])
        self.assertEqual(palette2, palette)
        self.assertEqual(sectors2[("knight", 0x9999, 4)], 0x1111)
        self.assertEqual(sectors2[("magician", fingerprint, 0)], 0x001F)
        self.assertNotIn(("magician", fingerprint, 1), sectors2)

    def test_rejects_overlapping_or_stale_sections(self):
        catalog, sections, _ = self.fixture()
        duplicate = dict(sections)
        duplicate["sections"] = sections["sections"] * 2
        with self.assertRaisesRegex(ValueError, "overlapping"):
            apply_section(catalog, duplicate, "magician", "Outfit", 0)
        stale = dict(sections)
        stale["rom_sha256"] = "00" * 32
        with self.assertRaisesRegex(ValueError, "do not match"):
            apply_section(catalog, stale, "magician", "Outfit", 0)

    def test_reads_legacy_palette_profile(self):
        catalog, sections, fingerprint = self.fixture()
        old = bytearray(b"MQ3MCL01" + bytes.fromhex(catalog["rom_sha256"]))
        for form in ("base", "knight", "climber", "magician"):
            old += struct.pack("<HQ", 1, 42)
            colors = [0] * 16
            colors[7] = 0x3210
            colors[1] = 0x1111
            mask = (1 << 7 if form == "climber" else
                    1 << 1 if form == "magician" else 0)
            old += struct.pack("<H16H", mask,
                               *colors)
        new, _ = apply_section(catalog, sections, "magician", "Outfit", 0x03E0,
                               bytes(old))
        palette, sectors = profile_edits(new, catalog["rom_sha256"])
        self.assertEqual(palette, {("climber", 7): 0x3210})
        self.assertEqual(sectors[("magician", fingerprint, 0)], 0x03E0)


if __name__ == "__main__":
    unittest.main()
