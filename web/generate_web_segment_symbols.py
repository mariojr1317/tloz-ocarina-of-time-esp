#!/usr/bin/env python3
"""Generate browser aliases for original ROM-segment linker symbols.

The decomp normally receives *_SegmentRomStart/End from the ROM linker
script. In the browser, the user's selected ROM provides the actual VROM
ranges through its DMADATA table. The CSV preserves the same DMADATA order
used by the overlay loaders, so these aliases resolve at runtime without
embedding ROM bytes.
"""
from __future__ import annotations

import argparse
import csv
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IDENTIFIER = re.compile(r"^[A-Za-z_]\w*$")


def declared_rom_segments(header: Path) -> set[str]:
    source = header.read_text(encoding="utf-8")
    names = set(re.findall(r"DECLARE_ROM_SEGMENT\(\s*(\w+)\s*\)", source))
    names.update("ovl_" + name for name in re.findall(
        r"DECLARE_OVERLAY_SEGMENT\(\s*(\w+)\s*\)", source
    ))
    # Exclude the macro parameter tokens from the declarations above.
    names.discard("name")
    names.discard("ovl_name")
    return names


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--csv", required=True, type=Path)
    parser.add_argument("--header", required=True, type=Path)
    args = parser.parse_args()

    declared = declared_rom_segments(ROOT / "include/segment_symbols.h")
    entries: list[tuple[str, int]] = []
    with args.csv.open(newline="", encoding="utf-8") as stream:
        for index, row in enumerate(csv.DictReader(stream)):
            name = (row.get("Name") or "").strip()
            if name in declared and IDENTIFIER.fullmatch(name):
                entries.append((name, index))

    csv_names = {name for name, _ in entries}
    missing = sorted(declared - csv_names)
    lines = [
        "#ifndef WEB_PORT_WEB_SEGMENT_SYMBOLS_H",
        "#define WEB_PORT_WEB_SEGMENT_SYMBOLS_H",
        "",
        "#include <stddef.h>",
        "#include <stdint.h>",
        '#include "ultra64.h"',
        "",
        "/* Runtime VROM boundaries from the selected ROM's DMADATA table. */",
        "uintptr_t WebDmaMgr_GetVromStart(size_t index);",
        "uintptr_t WebDmaMgr_GetVromEnd(size_t index);",
        "#define WEB_ROMFILE_INDEX_none 0xFFFFU",
        "",
    ]
    for name, index in entries:
        lines.append(f"#define WEB_ROMFILE_INDEX_{name} {index}U")
        lines.append(
            f"#define _{name}SegmentRomStart ((u8*)(uintptr_t)WebDmaMgr_GetVromStart({index}U))"
        )
        lines.append(
            f"#define _{name}SegmentRomEnd ((u8*)(uintptr_t)WebDmaMgr_GetVromEnd({index}U))"
        )
    lines += ["", "#endif /* WEB_PORT_WEB_SEGMENT_SYMBOLS_H */", ""]

    args.header.parent.mkdir(parents=True, exist_ok=True)
    args.header.write_text("\n".join(lines), encoding="utf-8")
    print(
        f"Generated {len(entries)} runtime ROM-segment aliases from {args.csv}; "
        f"{len(missing)} declared segment names were absent from the CSV."
    )
    if missing:
        print("Missing CSV entries: " + ", ".join(missing))
    if not entries:
        raise RuntimeError("No declared ROM segment names matched the CSV")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
