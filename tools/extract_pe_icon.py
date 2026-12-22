"""Extract the complete icon group from a locally supplied Windows executable.

Requires pefile. Reads resources only; the executable is never run.
"""

import argparse
from pathlib import Path
import struct

import pefile


def extract_icon(executable: Path, output: Path) -> int:
    image = pefile.PE(str(executable))
    icons = {}
    group = None
    for kind in image.DIRECTORY_ENTRY_RESOURCE.entries:
        if kind.id == 3:  # RT_ICON
            for entry in kind.directory.entries:
                language = entry.directory.entries[0]
                icons[entry.id] = image.get_data(language.data.struct.OffsetToData,
                                                  language.data.struct.Size)
        elif kind.id == 14 and group is None:  # RT_GROUP_ICON
            language = kind.directory.entries[0].directory.entries[0]
            group = image.get_data(language.data.struct.OffsetToData,
                                   language.data.struct.Size)
    if group is None:
        raise ValueError("executable has no icon group")
    count = struct.unpack_from("<H", group, 4)[0]
    if not 0 < count <= 256:
        raise ValueError("invalid icon count")
    offset = 6 + 16 * count
    entries = []
    for index in range(count):
        width, height, colors, reserved, planes, bits, size, resource = struct.unpack_from(
            "<BBBBHHIH", group, 6 + 14 * index)
        data = icons[resource]
        if len(data) != size:
            raise ValueError("icon resource size mismatch")
        entries.append((struct.pack("<BBBBHHII", width, height, colors, reserved,
                                    planes, bits, size, offset), data))
        offset += size
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("wb") as target:
        target.write(struct.pack("<HHH", 0, 1, count))
        for header, _ in entries:
            target.write(header)
        for _, data in entries:
            target.write(data)
    return count


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("executable", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    print(f"Extracted {extract_icon(args.executable, args.output)} icon sizes to {args.output}")
