"""Derive crisp Windows and SDL icon sizes from one user-supplied ICO."""

from io import BytesIO
from pathlib import Path
import struct

from PIL import Image


ICON_SIZES = (16, 24, 32, 48, 64, 128, 256)


def matching_icons(source: Path, desktop: Path, window: Path) -> None:
    with Image.open(source) as original:
        if original.format != "ICO" or original.width != original.height:
            raise ValueError("expected a square ICO source")
        pixels = original.convert("RGBA")

    desktop.parent.mkdir(parents=True, exist_ok=True)
    window.parent.mkdir(parents=True, exist_ok=True)

    # Explicit PNG entries keep each Windows size sharp. In particular, the
    # 32-pixel entry retains the source pixels instead of resampling them.
    entries = []
    offset = 6 + 16 * len(ICON_SIZES)
    for size in ICON_SIZES:
        frame = pixels.resize((size, size), Image.Resampling.NEAREST)
        encoded = BytesIO()
        frame.save(encoded, "PNG")
        payload = encoded.getvalue()
        edge = 0 if size == 256 else size
        entries.append((struct.pack("<BBBBHHII", edge, edge, 0, 0, 1, 32,
                                    len(payload), offset), payload))
        offset += len(payload)
    with desktop.open("wb") as output:
        output.write(struct.pack("<HHH", 0, 1, len(entries)))
        for header, _ in entries:
            output.write(header)
        for _, payload in entries:
            output.write(payload)

    # SDL3 loads this BMP directly. It uses the same white tile and black
    # border as the desktop icon, so no black rectangle is introduced.
    pixels.resize((48, 48), Image.Resampling.NEAREST).convert("RGB").save(window, "BMP")
