#!/usr/bin/env python3
"""Validate the Spanish localization catalog without altering game assets."""

from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any

CATALOG = Path(__file__).resolve().parent / "localization" / "es-ES.json"
REQUIRED_SECTIONS = ("ui", "pauseMenu", "terms")
REQUIRED_CONTROL_CODES = {
    "[A]", "[B]", "[C]", "[L]", "[R]", "[Z]",
    "[C-Up]", "[C-Down]", "[C-Left]", "[C-Right]", "[Control-Pad]",
}


def fail(message: str) -> None:
    print(f"ERROR: {message}", file=sys.stderr)
    raise SystemExit(1)


def check_string_map(section_name: str, values: Any) -> int:
    if not isinstance(values, dict) or not values:
        fail(f"'{section_name}' debe ser un objeto JSON no vacío")

    checked = 0
    for key, value in values.items():
        if not isinstance(key, str) or not key.strip():
            fail(f"'{section_name}' contiene una clave vacía")
        if not isinstance(value, str) or not value.strip():
            fail(f"'{section_name}.{key}' no tiene una traducción válida")
        try:
            value.encode("utf-8")
        except UnicodeEncodeError as exc:
            fail(f"'{section_name}.{key}' no se puede codificar como UTF-8: {exc}")
        checked += 1
    return checked


def main() -> int:
    path = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else CATALOG
    if not path.is_file():
        fail(f"No se encontró el catálogo: {path}")

    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        fail(f"No se pudo leer el JSON: {exc}")

    if data.get("locale") != "es-ES":
        fail("El campo 'locale' debe ser 'es-ES'")
    if not isinstance(data.get("displayName"), str) or not data["displayName"].strip():
        fail("Falta 'displayName'")
    if data.get("status") not in {"in-progress", "complete"}:
        fail("'status' debe ser 'in-progress' o 'complete'")

    total = 0
    for section in REQUIRED_SECTIONS:
        total += check_string_map(section, data.get(section))

    codes = data.get("controlCodes")
    if not isinstance(codes, list) or not all(isinstance(code, str) for code in codes):
        fail("'controlCodes' debe ser una lista de cadenas")
    missing = REQUIRED_CONTROL_CODES.difference(codes)
    if missing:
        fail("Faltan códigos de control: " + ", ".join(sorted(missing)))

    if not isinstance(data.get("coverage"), dict):
        fail("Falta el mapa de progreso 'coverage'")

    print(f"Catálogo válido: {total} cadenas, {len(codes)} códigos de control.")
    print(f"Estado de traducción: {data['status']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
