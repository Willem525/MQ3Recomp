"""Package a private, ROM-derived idle preview catalog as one local sidecar.

The ZIP contains graphics derived from the user's ROM and must stay on that
computer. Do not add its output to Git, the launcher executable, or releases.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path, PurePosixPath
from zipfile import ZIP_DEFLATED, ZipFile

from character_frames import ensure_private_output


FORMS = {
    "mickey-base-intro": "base",
    "mickey-cavaleiro": "armor1",
    "mickey-alpinista": "armor2",
    "mickey-magico": "armor3",
}


def safe_catalog_name(name: str) -> str:
    if (not isinstance(name, str) or not name or "\\" in name or
            PurePosixPath(name).is_absolute() or
            any(part in ("", ".", "..") for part in name.split("/"))):
        raise ValueError("invalid private catalog path")
    return name


def package_catalog(root: Path, output: Path,
                    knight_preview: Path | None = None,
                    knight_sections: Path | None = None) -> dict[str, int]:
    ensure_private_output(output)
    if output.exists():
        raise ValueError("catalog output already exists")
    fingerprints = json.loads((root / "mickey-form-fingerprints.json").read_text(encoding="utf-8"))
    bank_fingerprints = json.loads((root / "mickey-form-fingerprints-rom.json").read_text(encoding="utf-8"))
    sections = json.loads((root / "mickey-uniform-section.json").read_text(encoding="utf-8"))
    if knight_sections is not None:
        extra = json.loads(knight_sections.read_text(encoding="utf-8"))
        if extra.get("format") != 1 or extra.get("rom_sha256") != sections.get("rom_sha256"):
            raise ValueError("Knight sections belong to another ROM")
        sections["sections"].extend(extra["sections"])
    digest = fingerprints.get("rom_sha256")
    if (not isinstance(digest, str) or len(digest) != 64 or
            bank_fingerprints.get("rom_sha256") != digest or
            sections.get("rom_sha256") != digest or
            bank_fingerprints.get("fingerprint_source") != "rom_banks"):
        raise ValueError("catalog components belong to different ROMs")
    entries: dict[str, bytes] = {}
    for name in ("mickey-form-fingerprints.json", "mickey-form-fingerprints-rom.json"):
        entries[name] = (root / name).read_bytes()
    entries["mickey-uniform-section.json"] = (json.dumps(sections, ensure_ascii=False,
        separators=(",", ":")) + "\n").encode("utf-8")
    for folder, form in FORMS.items():
        folder_path = knight_preview if folder == "mickey-cavaleiro" and knight_preview else root / folder
        manifest = json.loads((folder_path / "manifest.json").read_text(encoding="utf-8"))
        if (manifest.get("character") != "Mickey" or manifest.get("form") != form or
                not isinstance(manifest.get("poses"), list) or
                not isinstance(manifest.get("frames"), list)):
            raise ValueError("incompatible private idle manifest")
        default = manifest.get("default_pose", 0)
        if type(default) is not int or not 0 <= default < len(manifest["poses"]):
            raise ValueError("invalid private idle pose")
        image = safe_catalog_name(manifest["poses"][default]["last_observed"])
        frame = next((item for item in manifest["frames"] if item.get("file") == image), None)
        if frame is None:
            raise ValueError("idle pose has no source frame")
        palette_map = safe_catalog_name(frame["palette_map"])
        for source in (image, palette_map):
            path = folder_path / source
            if not path.is_file() or path.stat().st_size > 8 << 20:
                raise ValueError("idle frame is missing or too large")
            entries[f"{folder}/{source}"] = path.read_bytes()
        minimal = {"character": "Mickey", "form": form, "default_pose": 0,
                   "poses": [{"last_observed": image}],
                   "frames": [{"file": image, "palette_map": palette_map}]}
        entries[f"{folder}/manifest.json"] = (json.dumps(minimal, ensure_ascii=False,
                                                           separators=(",", ":")) + "\n").encode("utf-8")
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(output, "w", ZIP_DEFLATED) as archive:
        for name, content in sorted(entries.items()):
            archive.writestr(name, content)
    return {"entries": len(entries), "bytes": output.stat().st_size}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--catalog", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--knight-preview", type=Path)
    parser.add_argument("--knight-sections", type=Path)
    args = parser.parse_args()
    try:
        stats = package_catalog(args.catalog, args.out,
                                args.knight_preview, args.knight_sections)
    except (KeyError, OSError, ValueError) as error:
        parser.error(str(error))
    print(f"private catalog: {args.out}")
    print(stats)


if __name__ == "__main__":
    main()
