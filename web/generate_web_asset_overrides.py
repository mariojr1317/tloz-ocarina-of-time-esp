#!/usr/bin/env python3
"""Create browser-only overrides for ROM-backed asset declarations.

The normal decomp headers declare object/scene resources as external C arrays.
For the web target those resources live in the user's selected ROM and are
addressed through the original segmented-address values. This script takes
the exact pointer macros emitted by generate_asset_headers.py and applies them
to temporary copies of the individual asset headers that game source files
actually include. No ROM data is embedded or generated here.
"""
from __future__ import annotations

import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MACRO_RE = re.compile(
    r"^\s*#define\s+([A-Za-z_]\w*)\s+(.+?)\s*$", re.MULTILINE
)
IDENTIFIER_RE = re.compile(r"\b[A-Za-z_]\w*\b")


def collect_segmented_macros(generated_root: Path) -> dict[str, str]:
    macros: dict[str, str] = {}
    for header in generated_root.rglob("*.h"):
        try:
            source = header.read_text(encoding="utf-8")
        except (OSError, UnicodeError):
            continue
        for match in MACRO_RE.finditer(source):
            name, value = match.groups()
            # Asset-address macros are the declarations rewritten by
            # generate_asset_headers.py --web-segmented-addresses.
            if "(uintptr_t)0x" not in value:
                continue
            previous = macros.get(name)
            if previous is not None and previous != value:
                raise RuntimeError(
                    f"Conflicting segmented address macros for {name}: "
                    f"{previous!r} vs {value!r}"
                )
            macros[name] = value
    return macros


def replace_extern_declarations(
    source: str, macros: dict[str, str]
) -> tuple[str, list[str]]:
    lines = source.splitlines()
    kept: list[str] = []
    replaced: list[str] = []
    for line in lines:
        if "extern" in line and ";" in line:
            matching = [
                name for name in IDENTIFIER_RE.findall(line)
                if name in macros
            ]
            if matching:
                # Asset headers use one-line extern declarations. Refuse to
                # silently rewrite ambiguous declarations containing multiple
                # independently mapped symbols.
                if len(matching) != 1:
                    raise RuntimeError(
                        "Multiple ROM-backed symbols in one declaration: " + line
                    )
                replaced.append(matching[0])
                continue
        kept.append(line)
    return "\n".join(kept) + "\n", replaced


def insert_before_final_guard(source: str, block: str) -> str:
    matches = list(
        re.finditer(r"^\s*#endif\b[^\n]*$", source, re.MULTILINE)
    )
    if matches:
        position = matches[-1].start()
        return source[:position] + block + "\n" + source[position:]
    return source.rstrip() + "\n\n" + block + "\n"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--generated-root", required=True, type=Path)
    parser.add_argument("--output-root", required=True, type=Path)
    args = parser.parse_args()

    macros = collect_segmented_macros(args.generated_root)
    if not macros:
        raise RuntimeError(
            f"No segmented asset macros found under {args.generated_root}"
        )

    source_headers = sorted((ROOT / "assets").rglob("*.h"))
    written = 0
    mapped_declarations = 0
    for source_header in source_headers:
        original = source_header.read_text(encoding="utf-8")
        rewritten, names = replace_extern_declarations(original, macros)
        if not names:
            continue

        unique_names = sorted(set(names))
        mapped_declarations += len(names)
        include = "#include <stdint.h>\n"
        if "#include <stdint.h>" not in rewritten:
            # Keep the include inside the original header guard where possible.
            guard_match = re.search(
                r"^(\s*#define\s+\w+[^\n]*\n)", rewritten, re.MULTILINE
            )
            if guard_match:
                insert_at = guard_match.end()
                rewritten = rewritten[:insert_at] + include + rewritten[insert_at:]
            else:
                rewritten = include + rewritten

        block = "/* Web target: these resources are read from the selected ROM. */\n"
        block += "\n".join(
            f"#define {name} {macros[name]}" for name in unique_names
        )
        output_header = args.output_root / source_header.relative_to(ROOT)
        output_header.parent.mkdir(parents=True, exist_ok=True)
        output_header.write_text(
            insert_before_final_guard(rewritten, block), encoding="utf-8"
        )
        written += 1

    print(
        f"Generated {written} browser asset-header overrides; "
        f"mapped {mapped_declarations} declarations from {len(macros)} ROM-backed symbols."
    )
    if mapped_declarations == 0:
        raise RuntimeError(
            "No source asset declarations matched the generated ROM symbols"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
