"""Build the per-user Windows installer for a matching local launcher asset."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


asset_dir = Path(__file__).resolve().parents[1] / "launcher" / "assets"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("version", help="distribution version, for example 0.1.1")
parser.add_argument("launcher", type=Path, help="matching mq3r-vVERSION.exe")
parser.add_argument("output", type=Path, help="resulting setup executable")
parser.add_argument("--icon", type=Path, default=asset_dir / "launcher.ico", help="local launcher ICO")
parser.add_argument("--cover", type=Path, default=asset_dir / "cover.jpg", help="local JPEG cover")
parser.add_argument("--go", default="go")
parser.add_argument("--rsrc", default="rsrc")
args = parser.parse_args()

if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", args.version):
    parser.error("the installer needs a stable version such as 0.1.1")
if args.launcher.name != f"mq3r-v{args.version}.exe":
    parser.error("launcher filename does not match the installer version")
for path in (args.launcher, args.icon, args.cover):
    if not path.is_file():
        parser.error(f"missing input: {path}")
go = shutil.which(args.go)
rsrc = shutil.which(args.rsrc)
if not go or not rsrc:
    parser.error("Go and rsrc are required")

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / "launcher"))
from icon_assets import matching_icons
from branding import make_branding

digest = hashlib.sha256(args.launcher.read_bytes()).hexdigest()
output = args.output.resolve()
with tempfile.TemporaryDirectory(prefix="mq3r-installer-") as temporary:
    work = Path(temporary)
    make_branding(work)
    for name in ("main_windows.go", "main_windows_test.go"):
        shutil.copyfile(root / "installer" / name, work / name)
    for name in ("go.mod", "go.sum", "mq3r.manifest"):
        shutil.copyfile(root / "launcher" / name, work / name)
    shutil.copyfile(args.launcher, work / "launcher.exe")
    matching_icons(args.icon, work / "launcher.ico", work / "window-icon.bmp")
    shutil.copyfile(args.cover, work / "cover.jpg")
    env = dict(os.environ, GOOS="windows", GOARCH="amd64", CGO_ENABLED="0", GOTOOLCHAIN="local")
    subprocess.run([str(Path(rsrc).resolve()), "-arch", "amd64", "-ico", "launcher.ico",
                    "-manifest", "mq3r.manifest", "-o", "icon_windows_amd64.syso"],
                   cwd=work, check=True)
    subprocess.run([str(Path(go).resolve()), "test", "./..."], cwd=work, env=env, check=True)
    output.parent.mkdir(parents=True, exist_ok=True)
    flags = f"-H=windowsgui -s -w -X main.installerVersion={args.version} -X main.launcherSHA256={digest}"
    subprocess.run([str(Path(go).resolve()), "build", "-trimpath", f"-ldflags={flags}",
                    "-o", str(output), "."], cwd=work, env=env, check=True)
print(f"Installer: {output}\nLauncher SHA-256: {digest}")
