#!/usr/bin/env python3
"""Inventory source-level blockers for a direct browser port of this decompilation.

This is a static inventory, not a compiler and not proof that the game builds.
It uses only Python's standard library so it can run in GitHub Actions.
"""
from __future__ import annotations

import argparse
import json
import re
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE_DIRS = ("src", "include", "data", "rsp")
SOURCE_SUFFIXES = {".c", ".h", ".s", ".S", ".inc", ".cpp", ".hpp"}

OS_API_RE = re.compile(r"\b(os[A-Z][A-Za-z0-9_]*)\s*\(")
INLINE_ASM_RE = re.compile(r"\b(?:__asm__|__asm|asm)\b")
GBI_RE = re.compile(r"\b(?:gSP|gDP)[A-Za-z0-9_]*\s*\(")
MIPS_INSN_RE = re.compile(
    r"\b(?:addiu|addu|subu|and|andi|or|ori|xor|xori|lui|"
    r"lw|sw|lh|sh|lb|sb|lwc1|swc1|"
    r"beq|bne|bgez|bgtz|blez|bltz|j|jal|jr|jalr|"
    r"mfc0|mtc0|mfc1|mtc1|multu|divu|mfhi|mflo)\b",
    re.IGNORECASE,
)


def read_text(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return ""


def source_files() -> list[Path]:
    files: list[Path] = []
    for directory in SOURCE_DIRS:
        base = ROOT / directory
        if base.exists():
            files.extend(
                path for path in base.rglob("*")
                if path.is_file() and path.suffix in SOURCE_SUFFIXES
            )
    return sorted(files)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--format",
        choices=("markdown", "json"),
        default="markdown",
        help="Output format (default: markdown).",
    )
    args = parser.parse_args()

    files = source_files()
    suffix_counts = Counter(path.suffix for path in files)
    os_api_counts: Counter[str] = Counter()
    os_api_files: set[str] = set()
    inline_asm_files: set[str] = set()
    mips_asm_files: set[str] = set()
    mips_instruction_counts: Counter[str] = Counter()
    gbi_counts: Counter[str] = Counter()
    gbi_files: set[str] = set()

    for path in files:
        relative = path.relative_to(ROOT).as_posix()
        source = read_text(path)

        api_hits = OS_API_RE.findall(source)
        if api_hits:
            os_api_files.add(relative)
            os_api_counts.update(api_hits)

        if INLINE_ASM_RE.search(source):
            inline_asm_files.add(relative)

        gbi_hits = GBI_RE.findall(source)
        if gbi_hits:
            gbi_files.add(relative)
            gbi_counts.update(gbi_hits)

        if path.suffix.lower() == ".s":
            insn_hits = MIPS_INSN_RE.findall(source)
            if insn_hits:
                mips_asm_files.add(relative)
                mips_instruction_counts.update(item.lower() for item in insn_hits)

    makefile = read_text(ROOT / "Makefile")
    build_facts = {
        "ido_compiler_option": "COMPILER ?= ido" in makefile,
        "gcc_compiler_option": "ifeq ($(COMPILER),gcc)" in makefile,
        "vr4300_target": "-march=vr4300" in makefile,
        "o32_abi": "-mabi=32" in makefile,
        "mips_assembler": "AS      := $(MIPS_BINUTILS_PREFIX)as" in makefile,
        "mips_linker": "LD      := $(MIPS_BINUTILS_PREFIX)ld" in makefile,
        "rom_is_default_target": ".DEFAULT_GOAL := rom" in makefile,
        "emscripten_target_in_makefile": bool(
            re.search(r"(?m)^[A-Za-z0-9_.-]*(?:wasm|web|html5)[A-Za-z0-9_.-]*\s*:", makefile, re.I)
            or "emcc " in makefile
            or "em++ " in makefile
        ),
    }

    report = {
        "scope": list(SOURCE_DIRS),
        "source_file_count": len(files),
        "file_counts_by_extension": dict(sorted(suffix_counts.items())),
        "inline_assembly_file_count": len(inline_asm_files),
        "inline_assembly_files": sorted(inline_asm_files),
        "mips_assembly_file_count": len(mips_asm_files),
        "mips_instruction_occurrences": int(sum(mips_instruction_counts.values())),
        "mips_instruction_sample": dict(mips_instruction_counts.most_common(20)),
        "libultra_api_file_count": len(os_api_files),
        "libultra_api_symbol_count": len(os_api_counts),
        "libultra_api_occurrences": int(sum(os_api_counts.values())),
        "most_referenced_os_api": dict(os_api_counts.most_common(30)),
        "gbi_macro_file_count": len(gbi_files),
        "gbi_macro_symbol_count": len(gbi_counts),
        "most_referenced_gbi_macro": dict(gbi_counts.most_common(20)),
        "makefile_facts": build_facts,
        "limitations": [
            "Lexical counts can include declarations, comments and strings; they are leads for review, not call-graph reachability.",
            "The report does not compile, emulate, render or execute the game.",
            "A zero count for a pattern does not prove that a subsystem is portable.",
        ],
    }

    if args.format == "json":
        print(json.dumps(report, indent=2, ensure_ascii=False))
        return 0

    print("# Auditoria estatica del port web")
    print()
    print("> Inventario de codigo fuente; no es una compilacion ni una prueba de juego.")
    print()
    print("## Archivos")
    print()
    print(f"- Archivos C/C++/headers/assembly analizados: **{report['source_file_count']}**")
    print(f"- Archivos con ensamblador inline detectado: **{report['inline_assembly_file_count']}**")
    print(f"- Archivos de assembly con instrucciones MIPS detectadas: **{report['mips_assembly_file_count']}**")
    print(f"- Archivos con llamadas/simbolos os*: **{report['libultra_api_file_count']}**")
    print(f"- Archivos con macros GBI gSP*/gDP*: **{report['gbi_macro_file_count']}**")
    print()
    print("## Makefile original")
    print()
    print("| Comprobacion | Detectada |")
    print("|---|---:|")
    for key, value in build_facts.items():
        print(f"| **{key}** | {'si' if value else 'no'} |")
    print()
    print("## APIs OS mas frecuentes")
    print()
    print("| Simbolo | Coincidencias |")
    print("|---|---:|")
    for symbol, count in os_api_counts.most_common(30):
        print(f"| {symbol} | {count} |")
    print()
    print("## Macros GBI mas frecuentes")
    print()
    print("| Macro | Coincidencias |")
    print("|---|---:|")
    for symbol, count in gbi_counts.most_common(20):
        print(f"| {symbol} | {count} |")
    print()
    print("## Limites")
    print()
    for limitation in report["limitations"]:
        print(f"- {limitation}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
