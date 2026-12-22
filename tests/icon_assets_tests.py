"""Synthetic checks for the shared desktop and SDL icon conversion."""

from pathlib import Path
import tempfile
import unittest

from PIL import Image, ImageDraw

from launcher.icon_assets import ICON_SIZES, matching_icons


class IconAssetsTests(unittest.TestCase):
    def test_all_sizes_keep_the_source_pixels_and_window_matches(self):
        with tempfile.TemporaryDirectory() as temp:
            directory = Path(temp)
            source = directory / "source.ico"
            desktop = directory / "launcher.ico"
            window = directory / "window.bmp"
            art = Image.new("RGBA", (32, 32), "black")
            draw = ImageDraw.Draw(art)
            draw.rectangle((2, 2, 29, 29), fill="white")
            draw.rectangle((9, 5, 21, 25), fill=(212, 56, 48, 255))
            draw.rectangle((12, 12, 17, 17), fill=(32, 48, 112, 255))
            art.save(source, format="ICO", sizes=[(32, 32)])

            matching_icons(source, desktop, window)

            with Image.open(desktop) as converted:
                self.assertEqual(converted.info["sizes"], set((n, n) for n in ICON_SIZES))
                self.assertEqual(converted.ico.getimage((32, 32)).convert("RGBA").tobytes(),
                                 art.tobytes())
                medium = converted.ico.getimage((48, 48)).convert("RGBA")
                self.assertEqual(medium.getpixel((0, 0)), (0, 0, 0, 0))
                self.assertEqual(medium.crop((8, 8, 40, 40)).tobytes(), art.tobytes())
                large = converted.ico.getimage((256, 256)).convert("RGBA")
                self.assertEqual(large.getpixel((0, 0)), (0, 0, 0, 255))
                self.assertEqual(large.getpixel((24, 24)), (255, 255, 255, 255))
            with Image.open(window) as game:
                self.assertEqual(game.size, (32, 32))
                self.assertEqual(game.convert("RGB").tobytes(),
                                 art.convert("RGB").tobytes())

    def test_complete_ico_is_preserved_and_its_48_pixel_frame_is_used(self):
        with tempfile.TemporaryDirectory() as temp:
            directory = Path(temp)
            source = directory / "source.ico"
            complete = directory / "complete.ico"
            desktop = directory / "desktop.ico"
            window = directory / "window.bmp"
            Image.new("RGBA", (32, 32), "red").save(source, format="ICO", sizes=[(32, 32)])
            matching_icons(source, complete, directory / "fallback.bmp")
            matching_icons(complete, desktop, window)
            self.assertEqual(desktop.read_bytes(), complete.read_bytes())
            with Image.open(complete) as original, Image.open(window) as game:
                self.assertEqual(game.size, (48, 48))
                self.assertEqual(game.convert("RGB").tobytes(),
                                 original.ico.getimage((48, 48)).convert("RGB").tobytes())


if __name__ == "__main__":
    unittest.main()
