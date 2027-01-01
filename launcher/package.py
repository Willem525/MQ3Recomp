"""Build the standalone Windows x64 launcher from this source tree."""
import argparse
import os
import re
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

from branding import make_branding
from icon_assets import matching_icons

asset_dir = Path(__file__).resolve().parent / "assets"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("output", type=Path, help="path to the resulting mq3r.exe")
parser.add_argument("--go", default="go", help="path to the Go toolchain")
parser.add_argument("--rsrc", default="rsrc", help="path to the Windows resource compiler rsrc")
parser.add_argument("--cmake-wheel", type=Path, required=True,
                    help="CMake 4.2.3 Windows x64 wheel from PyPI")
parser.add_argument("--public-version", help="distribution version, for example 0.1.0-rc")
parser.add_argument("--cover", type=Path, default=asset_dir / "cover.jpg", help="local JPEG cover for the launcher")
parser.add_argument("--game-icon", type=Path, help="legacy BMP fallback when no launcher ICO is supplied")
parser.add_argument("--launcher-icon", type=Path, default=asset_dir / "launcher.ico", help="local ICO used for both launcher and game icons")
parser.add_argument("--console", action="store_true", help="keep a console for diagnosing startup")
args = parser.parse_args()
linker_flags = "-s -w" if args.console else "-H=windowsgui -s -w"
if args.public_version:
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+(?:-rc(?:\.[0-9]+)?)?", args.public_version):
        parser.error("use a version such as 0.1.0-rc or 0.1.0")
    linker_flags += f" -X main.launcherVersion={args.public_version}"
    if not all((args.cover, args.launcher_icon)):
        parser.error("distribution packages require --cover and --launcher-icon")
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
        for folder in ("src", "include", "tests", "tools", "vendor", "launcher", "docs"):
            for file in sorted((root / folder).rglob("*")):
                if not file.is_file() or "__pycache__" in file.parts or file.name == "Launcher.ps1":
                    continue
                if folder == "tests" and "data" in file.relative_to(root / "tests").parts:
                    continue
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
    for name in ("main_windows.go", "runtime_windows.go", "locale_windows.go", "requirements_windows.go", "theme_windows.go", "input_windows.go", "pages_windows.go", "worker_windows.go", "update_windows.go", "update_windows_test.go", "character_profile_windows.go", "character_profile_windows_test.go", "character_catalog_store_windows.go", "character_catalog_store_windows_test.go", "character_catalog_generate_windows.go", "character_catalog_generate_windows_test.go", "mickey_palettes.json", "character_sidecar_windows_test.go", "character_sections_windows.go", "character_sections_windows_test.go", "character_customizer_windows.go", "language_flags.png", "go.mod", "go.sum", "mq3r.manifest"):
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
