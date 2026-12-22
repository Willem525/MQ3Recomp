"""Build the standalone Windows x64 launcher from this source tree."""
import argparse
import os
import re
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

from PIL import Image, ImageDraw, ImageFont
from icon_assets import matching_icons


def make_branding(work: Path) -> None:
    """Create original geometric artwork; no game assets enter the package."""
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

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("output", type=Path, help="path to the resulting mq3r.exe")
parser.add_argument("--go", default="go", help="path to the Go toolchain")
parser.add_argument("--rsrc", default="rsrc", help="path to the Windows resource compiler rsrc")
parser.add_argument("--cmake-wheel", type=Path, required=True,
                    help="CMake 4.2.3 Windows x64 wheel from PyPI")
parser.add_argument("--public-version", help="distribution version, for example 0.1.0-rc")
parser.add_argument("--cover", type=Path, help="local JPEG cover for the launcher")
parser.add_argument("--game-icon", type=Path, help="legacy BMP fallback when no launcher ICO is supplied")
parser.add_argument("--launcher-icon", type=Path, help="local ICO used for both launcher and game icons")
parser.add_argument("--console", action="store_true", help="keep a console for diagnosing startup")
args = parser.parse_args()
linker_flags = "-s -w" if args.console else "-H=windowsgui -s -w"
if args.public_version:
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:-rc(?:\.[0-9]+)?)?", args.public_version):
        parser.error("use a version such as 0.1.0-rc or 0.1.0")
    linker_flags += f" -X main.launcherVersion={args.public_version}"
    if args.public_version != "0.1.0-rc" and not all((args.cover, args.launcher_icon)):
        parser.error("this version requires --cover and --launcher-icon")
if args.cmake_wheel.name != "cmake-4.2.3-py3-none-win_amd64.whl":
    parser.error("use cmake-4.2.3-py3-none-win_amd64.whl")
root = Path(__file__).resolve().parents[1]
output = args.output.resolve()
tool = shutil.which(args.go)
if tool is None:
    parser.error(f"Go toolchain not found: {args.go}")

rsrc = shutil.which(args.rsrc)
if rsrc is None:
    parser.error(f"resource compiler not found: {args.rsrc}")

with tempfile.TemporaryDirectory(prefix="mq3r-package-") as temporary:
    work = Path(temporary)
    make_branding(work)
    for source_path, target_name in ((args.cover, "cover.jpg"),
                                     (args.game_icon, "default.bmp"),
                                     (args.launcher_icon, "launcher.ico")):
        if source_path is not None:
            if not source_path.is_file():
                parser.error(f"local image not found: {source_path}")
            shutil.copyfile(source_path, work / target_name)
    if args.launcher_icon is not None:
        matching_icons(args.launcher_icon, work / "launcher.ico", work / "default.bmp")
    with ZipFile(work / "Source.zip", "w", ZIP_DEFLATED) as archive:
        for name in ("CMakeLists.txt", "README.md", "README.en.md"):
            archive.write(root / name, name)
        for folder in ("src", "include", "tests", "vendor", "launcher"):
            for file in sorted((root / folder).rglob("*")):
                if file.is_file() and "__pycache__" not in file.parts and file.name != "Launcher.ps1":
                    archive.write(file, file.relative_to(root).as_posix())
    cmake_prefix = "cmake/data/"
    with ZipFile(args.cmake_wheel) as wheel, ZipFile(work / "CMake.zip", "w", ZIP_DEFLATED) as cmake:
        required = (cmake_prefix + "bin/cmake.exe", cmake_prefix + "share/cmake-4.2/Modules/CMake.cmake")
        if not all(name in wheel.namelist() for name in required):
            parser.error("the wheel is missing the Windows CMake executable or modules")
        for entry in wheel.infolist():
            if entry.is_dir():
                continue
            if entry.filename.startswith(cmake_prefix):
                cmake.writestr(entry.filename.removeprefix(cmake_prefix), wheel.read(entry))
            elif entry.filename.startswith("cmake-4.2.3.dist-info/licenses/"):
                cmake.writestr(entry.filename, wheel.read(entry))
    for name in ("main_windows.go", "runtime_windows.go", "locale_windows.go", "requirements_windows.go", "theme_windows.go", "input_windows.go", "pages_windows.go", "worker_windows.go", "update_windows.go", "update_windows_test.go", "language_flags.png", "go.mod", "go.sum", "mq3r.manifest"):
        shutil.copyfile(root / "launcher" / name, work / name)
    env = dict(os.environ, GOOS="windows", GOARCH="amd64", CGO_ENABLED="0", GOTOOLCHAIN="local")
    subprocess.run(
        [str(Path(rsrc).resolve()), "-arch", "amd64", "-ico", "launcher.ico", "-manifest", "mq3r.manifest",
         "-o", "icon_windows_amd64.syso"], cwd=work, check=True,
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(Path(tool).resolve()), "test", "./..."], cwd=work, env=env, check=True)
    subprocess.run(
        [str(Path(tool).resolve()), "build", "-trimpath", f"-ldflags={linker_flags}",
         "-o", str(output), "."], cwd=work, env=env, check=True,
    )
