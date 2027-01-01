"""Original geometric artwork shared by the launcher and installer packages."""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


def make_branding(work: Path) -> None:
    size = 256
    icon = Image.new("RGB", (size, size))
    pixels = icon.load()
    for y in range(size):
        for x in range(size):
            pixels[x, y] = (35 + y // 20, 19 + y // 30, 57 + y // 10)
    draw = ImageDraw.Draw(icon)
    draw.rounded_rectangle((12, 12, 243, 243), radius=45, outline=(211, 165, 76), width=9)
    draw.ellipse((51, 51, 205, 205), outline=(249, 215, 143), width=13)
    draw.arc((80, 80, 176, 176), 35, 325, fill=(249, 215, 143), width=17)
    draw.line((159, 157, 191, 192), fill=(249, 215, 143), width=16)
    icon.save(work / "launcher.ico", sizes=[(16, 16), (32, 32), (48, 48), (256, 256)])
    icon.resize((64, 64), Image.Resampling.LANCZOS).save(work / "default.bmp")

    cover = Image.new("RGB", (800, 600))
    pixels = cover.load()
    for y in range(600):
        for x in range(800):
            pixels[x, y] = (31 + y // 34, 18 + y // 48, 51 + y // 20)
    draw = ImageDraw.Draw(cover)
    draw.rounded_rectangle((55, 55, 745, 545), radius=52, outline=(174, 130, 62), width=5)
    cover.paste(icon.resize((230, 230), Image.Resampling.LANCZOS), (285, 110))
    font = ImageFont.load_default(size=35)
    draw.text((400, 402), "MAGICAL QUEST 3 RECOMP", fill=(249, 215, 143), font=font, anchor="mm")
    draw.text((400, 457), "Local AOT  |  Windows x64", fill=(222, 205, 184),
              font=ImageFont.load_default(size=23), anchor="mm")
    cover.save(work / "cover.jpg", quality=90)
