"""Build the standalone Windows x64 launcher from this source tree."""
import argparse
import os
import re
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("output", type=Path, help="path to the resulting mq3r.exe")
parser.add_argument("--go", default="go", help="path to the Go toolchain")
parser.add_argument("--rsrc", default="rsrc", help="path to the Windows resource compiler rsrc")
parser.add_argument("--cmake-wheel", type=Path, required=True,
                    help="CMake 4.2.3 Windows x64 wheel from PyPI")
parser.add_argument("--public-version", help="version displayed and compared in a public release")
args = parser.parse_args()
linker_flags = "-H=windowsgui -s -w"
if args.public_version:
    if not re.fullmatch(r"[0-9]+\.[0-9]+(?:\.[0-9]+)?", args.public_version):
        parser.error("use a numeric version such as 0.1.1")
    linker_flags += f" -X main.launcherVersion={args.public_version}"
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
    with ZipFile(work / "Source.zip", "w", ZIP_DEFLATED) as archive:
        for name in ("CMakeLists.txt", "README.md"):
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
    for name in ("main_windows.go", "runtime_windows.go", "locale_windows.go", "requirements_windows.go", "theme_windows.go", "input_windows.go", "pages_windows.go", "worker_windows.go", "launcher.ico", "default.bmp", "cover.jpg", "language_flags.png", "go.mod", "go.sum", "mq3r.manifest"):
        shutil.copyfile(root / "launcher" / name, work / name)
    env = dict(os.environ, GOOS="windows", GOARCH="amd64", CGO_ENABLED="0", GOTOOLCHAIN="local")
    subprocess.run(
        [str(Path(rsrc).resolve()), "-arch", "amd64", "-ico", "launcher.ico", "-manifest", "mq3r.manifest",
         "-o", "icon_windows_amd64.syso"], cwd=work, check=True,
    )
    output.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [str(Path(tool).resolve()), "build", "-trimpath", f"-ldflags={linker_flags}",
         "-o", str(output), "."], cwd=work, env=env, check=True,
    )
