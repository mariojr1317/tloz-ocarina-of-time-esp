#!/usr/bin/env python3
"""Prepare original overlay C sources for a ROM-backed WebAssembly build.

Missing .inc.c files are not replaced with made-up game data. For compilation,
this script creates correctly-sized zero initializers in the temporary build
directory, then appends loaders that overwrite those arrays from the user's
local ROM overlay bytes before the original game starts.
"""
from __future__ import annotations

import argparse
import csv
from pathlib import Path
import re
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]

INCLUDE_RE = re.compile(
    r'^\s*#include\s+"(?P<path>assets/overlays/(?P<overlay>[^/]+)/(?P<file>[^"]+)\.inc\.c)"',
    re.MULTILINE,
)
DECL_RE = re.compile(
    r'(?:static\s+)?(?:const\s+)?(?P<type>[A-Za-z_]\w*)\s+'
    r'(?P<name>[A-Za-z_]\w*)\s*\[\s*(?P<count>[^\]]*)\s*\]\s*=\s*\{\s*
TYPE_SIZES = {
    "Gfx": 8,
    "Vtx": 16,
    "Mtx": 64,
    "u8": 1,
    "s8": 1,
    "u16": 2,
    "s16": 2,
    "u32": 4,
    "s32": 4,
    "u64": 8,
    "s64": 8,
}

def load_segment_info(csv_path: Path) -> dict[str, tuple[int, int]]:
    result: dict[str, tuple[int, int]] = {}
    with csv_path.open(newline="", encoding="utf-8") as stream:
        for index, row in enumerate(csv.DictReader(stream)):
            name = (row.get("Name") or "").strip()
            vram_text = (row.get("VRAM start") or "").strip()
            if name:
                vram_start = int(vram_text, 16) if vram_text else 0
                result[name] = (index, vram_start)
    return result


def find_resource(xml_path: Path, overlay: str, resource_name: str) -> ET.Element:
    if not xml_path.is_file():
        raise RuntimeError(f"Missing original XML descriptor for {overlay}: {xml_path}")
    document = ET.parse(xml_path).getroot()
    file_node = next(
        (node for node in document.iter("File") if node.attrib.get("Name") == overlay),
        None,
    )
    if file_node is None:
        raise RuntimeError(f"{xml_path} has no File Name={overlay}")
    return next(
        (node for node in list(file_node) if node.attrib.get("Name") == resource_name),
        None,
    )


def resource_size(resource: ET.Element, c_type: str, declared_count: str) -> tuple[int, int, str]:
    tag = resource.tag
    if tag == "Texture":
        width = int(resource.attrib["Width"], 0)
        height = int(resource.attrib["Height"], 0)
        bits_match = re.search(r"(\d+)$", resource.attrib["Format"])
        if bits_match is None:
            raise RuntimeError(f"Unknown texture format {resource.attrib['Format']}")
        bits_per_pixel = int(bits_match.group(1))
        total_bits = width * height * bits_per_pixel
        if total_bits % 8:
            raise RuntimeError(f"Unaligned texture size for {resource.attrib['Name']}")
        size = total_bits // 8
        if c_type not in TYPE_SIZES or size % TYPE_SIZES[c_type]:
            raise RuntimeError(f"Texture {resource.attrib['Name']} type {c_type} does not match {size} bytes")
        return size, size // TYPE_SIZES[c_type], "bytes"

    if tag == "Array":
        count = int(resource.attrib["Count"], 0)
        child = next(iter(list(resource)), None)
        child_type = child.tag if child is not None else c_type
        if child_type != c_type:
            raise RuntimeError(
                f"Array {resource.attrib['Name']} uses XML element {child_type} but C type {c_type}"
            )
        element_size = TYPE_SIZES.get(c_type)
        if element_size is None:
            raise RuntimeError(f"Unsupported array element type {c_type}")
        kind = {"Vtx": "vtx", "Mtx": "swap16", "Gfx": "swap32"}.get(c_type, "swap16" if element_size == 2 else "swap32" if element_size == 4 else "bytes")
        return count * element_size, count, kind

    if tag == "DList":
        if c_type != "Gfx":
            raise RuntimeError(f"Display list {resource.attrib['Name']} is declared as {c_type}, not Gfx")
        if not declared_count.isdigit():
            raise RuntimeError(f"Display list {resource.attrib['Name']} needs a fixed C array length")
        count = int(declared_count)
        return count * TYPE_SIZES["Gfx"], count, "swap32"

    if tag == "Mtx":
        if c_type != "Mtx":
            raise RuntimeError(f"Matrix {resource.attrib['Name']} is declared as {c_type}, not Mtx")
        count = int(declared_count) if declared_count.isdigit() else 1
        return count * TYPE_SIZES["Mtx"], count, "swap16"

    raise RuntimeError(
        f"Unsupported included resource type {tag} for {resource.attrib.get('Name', '?')}"
    )


def make_placeholder(c_type: str, count: int, is_unsized: bool) -> str:
    if c_type in {"Gfx", "Vtx", "Mtx"}:
        entries = count if is_unsized else 1
        return "\n".join("{0}," for _ in range(entries)) + "\n"
    return "0,\n"


def function_name(source_path: str) -> str:
    return "WebAssets_Load_" + re.sub(r"[^A-Za-z0-9_]", "_", source_path)


def prepare(root: Path, output: Path, version: str) -> list[str]:
    segment_csv = root / "baseroms" / version / "segments.csv"
    segments = load_segment_info(segment_csv)
    stub_root = output / "asset_stubs"
    source_root = output / "generated_sources"
    overlay_sources = sorted((root / "src/overlays").rglob("*.c"))
    loaders: list[tuple[str, int, list[dict[str, object]]]] = []
    prepared_sources: list[str] = []

    for source_path in overlay_sources:
        source_rel = source_path.relative_to(root).as_posix()
        if source_rel.endswith(".inc.c"):
            continue
        source_text = source_path.read_text(encoding="utf-8")
        include_matches = list(INCLUDE_RE.finditer(source_text))
        if not include_matches:
            continue

        appended_assets: list[dict[str, object]] = []
        xml_path = root / "assets" / "xml" / "overlays" / f"{include_matches[0].group('overlay')}.xml"
        xml_document = ET.parse(xml_path).getroot()
        file_node = next(
            (node for node in xml_document.iter("File") if node.attrib.get("Name") == include_matches[0].group("overlay")),
            None,
        )
        if file_node is None:
            raise RuntimeError(f"{xml_path} has no overlay file descriptor")
        collision_nodes = [node for node in list(file_node) if node.tag == "Collision"]

        for include_match in include_matches:
            overlay = include_match.group("overlay")
            include_path = include_match.group("path")
            include_file = include_match.group("file") + ".inc.c"
            resource_name = include_file.removesuffix(".inc.c").split(".", 1)[0]
            resource = find_resource(xml_path, overlay, resource_name)
            prefix = source_text[: include_match.start()]
            declarations = list(DECL_RE.finditer(prefix))
            declaration = declarations[-1] if declarations else None

            if resource is not None and resource.tag == "Collision":
                single = list(SINGLE_DECL_RE.finditer(prefix))
                structure = single[-1] if single else None
                if structure is None or structure.group("type") != "CollisionHeader":
                    raise RuntimeError(f"Cannot match CollisionHeader declaration for {include_path} in {source_rel}")
                symbol = structure.group("name")
                if symbol != resource_name:
                    raise RuntimeError(f"Collision include {include_path} is inside declaration for {symbol}")
                offset = int(resource.attrib["Offset"], 0)
                kind = "collision_header"
                size = 0x2C
                count = 1
                c_type = "CollisionHeader"
                collision_name = resource_name
                collision_offset = offset
                field_offset = 0
            elif resource is None:
                child_suffix = next(
                    (
                        suffix
                        for suffix in COLLISION_CHILDREN
                        if any(
                            node.attrib.get("Name", "").removesuffix("Col") + suffix == resource_name
                            for node in collision_nodes
                        )
                    ),
                    None,
                )
                if child_suffix is None or declaration is None:
                    raise RuntimeError(f"{xml_path} has no resource named {resource_name}")
                collision = next(
                    node for node in collision_nodes
                    if node.attrib.get("Name", "").removesuffix("Col") + child_suffix == resource_name
                )
                c_type = declaration.group("type")
                symbol = declaration.group("name")
                declared_count = declaration.group("count").strip()
                expected_type, field_offset, kind = COLLISION_CHILDREN[child_suffix]
                if symbol != resource_name or c_type != expected_type:
                    raise RuntimeError(
                        f"Collision child {resource_name} expected {expected_type}, found {c_type} {symbol}"
                    )
                try:
                    count = int(declared_count, 0)
                except ValueError as exc:
                    raise RuntimeError(f"Collision child {resource_name} needs a fixed C array length") from exc
                if count <= 0:
                    raise RuntimeError(f"Collision child {resource_name} has an invalid array length")
                size = count * COLLISION_TYPE_SIZES[c_type]
                collision_name = collision.attrib["Name"]
                collision_offset = int(collision.attrib["Offset"], 0)
                field_offset = int(field_offset)
                offset = 0
            else:
                if declaration is None:
                    raise RuntimeError(f"Cannot match an array declaration for {include_path} in {source_rel}")
                c_type = declaration.group("type")
                symbol = declaration.group("name")
                declared_count = declaration.group("count").strip()
                if symbol != resource_name:
                    raise RuntimeError(
                        f"Include {include_path} is inside declaration for {symbol}, expected {resource_name}"
                    )
                size, count, kind = resource_size(resource, c_type, declared_count)
                offset = int(resource.attrib["Offset"], 0)
                collision_name = ""
                collision_offset = 0
                field_offset = 0

            stub_path = stub_root / include_path
            stub_path.parent.mkdir(parents=True, exist_ok=True)
            unsized = (declaration is not None and declaration.group("count").strip() == "")
            if kind == "collision_header":
                stub_path.write_text("{0},\n", encoding="utf-8")
            else:
                stub_path.write_text(make_placeholder(c_type, count, unsized), encoding="utf-8")

            appended_assets.append(
                {
                    "symbol": symbol,
                    "offset": offset if kind not in COLLISION_CHILDREN.values() else 0,
                    "size": size,
                    "kind": kind,
                    "count": count,
                    "collision_name": collision_name,
                    "collision_offset": collision_offset,
                    "field_offset": field_offset,
                }
            )

        overlay = include_matches[0].group("overlay")
        if any(match.group("overlay") != overlay for match in include_matches):
            raise RuntimeError(f"One C source references more than one overlay: {source_rel}")
        if overlay not in segments:
            raise RuntimeError(f"{overlay} is missing from {segment_csv}")
        index, overlay_vram_start = segments[overlay]
        if overlay_vram_start == 0:
            raise RuntimeError(f"{overlay} has no VRAM start in {segment_csv}")
        function = function_name(source_rel)

        loader_lines = [
            "",
            "/* Generated ROM-backed initializer for this original overlay source. */",
            "#include <stddef.h>",
            "#include <stdlib.h>",
            "#include <string.h>",
            "extern u16 WebOverlay_ReadBE16(const u8* data);",
            "extern u32 WebOverlay_ReadBE32(const u8* data);",
            "extern void WebOverlay_Swap16(void* data, size_t size);",
            "extern void WebOverlay_Swap32(void* data, size_t size);",
            "extern void WebOverlay_SwapVtx(void* data, size_t size);",
            f"s32 {function}(const u8* overlayData, size_t overlaySize) {{",
            "    if (overlayData == NULL) return -1;",
        ]
        required_end = max(
            int(item["offset"]) + int(item["size"])
            for item in appended_assets
            if str(item["kind"]) == "collision_header" or str(item["kind"]) not in COLLISION_CHILD_KINDS
        ) if any(
            str(item["kind"]) == "collision_header" or str(item["kind"]) not in COLLISION_CHILDREN.values()
            for item in appended_assets
        ) else 0
        if required_end:
            loader_lines.append(f"    if (overlaySize < 0x{required_end:X}U) return -2;")

        children_by_collision: dict[str, dict[str, str]] = {}
        for item in appended_assets:
            if str(item["kind"]) in COLLISION_CHILD_KINDS:
                children_by_collision.setdefault(str(item["collision_name"]), {})[str(item["kind"])] = str(item["symbol"])

        for item in appended_assets:
            symbol = str(item["symbol"])
            size = int(item["size"])
            kind = str(item["kind"])
            if kind == "collision_header":
                offset = int(item["offset"])
                loader_lines += [
                    f"    if (sizeof({symbol}) != 0x2CU || overlaySize < 0x{offset + 0x2C:X}U) return -3;",
                    f"    memcpy(&{symbol}, overlayData + 0x{offset:X}U, 0x2CU);",
                    f"    WebOverlay_Swap16(&{symbol}, 0x10U);",
                    f"    WebOverlay_Swap16((u8*)&{symbol} + 0x14U, 2U);",
                    f"    WebOverlay_Swap16((u8*)&{symbol} + 0x24U, 2U);",
                ]
                children = children_by_collision.get(symbol, {})
                for child_kind, field_name, null_expr, ptr_type in (
                    ("collision_vtx", "vtxList", f"{symbol}.numVertices", "Vec3s*"),
                    ("collision_poly", "polyList", f"{symbol}.numPolygons", "CollisionPoly*"),
                    ("collision_surface", "surfaceTypeList", f"{symbol}.numPolygons", "SurfaceType*"),
                    ("collision_bgcam", "bgCamList", "1", "BgCamInfo*"),
                    ("collision_water", "waterBoxes", f"{symbol}.numWaterBoxes", "WaterBox*"),
                ):
                    child_symbol = children.get(child_kind)
                    if child_symbol:
                        loader_lines.append(f"    {symbol}.{field_name} = ({ptr_type}){child_symbol};")
                    else:
                        loader_lines.append(f"    if ({null_expr} != 0U) return -4;")
                        loader_lines.append(f"    {symbol}.{field_name} = NULL;")
            elif kind in COLLISION_CHILD_KINDS:
                collision_offset = int(item["collision_offset"])
                field_offset = int(item["field_offset"])
                vram_start = overlay_vram_start
                child_vram_offset = f"WebOverlay_ReadBE32(overlayData + 0x{collision_offset + field_offset:X}U)"
                loader_lines += [
                    f"    if (sizeof({symbol}) != 0x{size:X}U) return -5;",
                    f"    {{ u32 address = {child_vram_offset}; size_t offset; if (address == 0U || address < 0x{vram_start:X}U) return -6; offset = (size_t)(address - 0x{vram_start:X}U); if (offset > overlaySize || 0x{size:X}U > overlaySize - offset) return -7; memcpy({symbol}, overlayData + offset, 0x{size:X}U); }}",
                ]
                if kind == "collision_vtx" or kind == "collision_poly":
                    loader_lines.append(f"    WebOverlay_Swap16({symbol}, sizeof({symbol}));")
                elif kind == "collision_surface":
                    loader_lines.append(f"    WebOverlay_Swap32({symbol}, sizeof({symbol}));")
                elif kind == "collision_bgcam":
                    loader_lines += [
                        f"    for (size_t i = 0; i < {int(item['count'])}U; i++) {{",
                        f"        const u8* raw = overlayData + (size_t)(WebOverlay_ReadBE32(overlayData + 0x{collision_offset + field_offset:X}U) - 0x{vram_start:X}U) + i * 8U;",
                        f"        u32 dataAddress = WebOverlay_ReadBE32(raw + 4U);",
                        f"        s16 dataCount = (s16)WebOverlay_ReadBE16(raw + 2U);",
                        f"        {symbol}[i].setting = WebOverlay_ReadBE16(raw);",
                        f"        {symbol}[i].count = dataCount;",
                        "        if (dataAddress == 0U) {",
                        f"            {symbol}[i].bgCamFuncData = NULL;",
                        "        } else {",
                        f"            size_t dataOffset; size_t dataSize; void* cameraData;",
                        f"            if (dataCount <= 0 || dataAddress < 0x{vram_start:X}U) return -8;",
                        f"            dataOffset = (size_t)(dataAddress - 0x{vram_start:X}U);",
                        "            dataSize = (size_t)dataCount * 0x12U;",
                        "            if (dataOffset > overlaySize || dataSize > overlaySize - dataOffset) return -9;",
                        "            cameraData = malloc(dataSize); if (cameraData == NULL) return -10;",
                        "            memcpy(cameraData, overlayData + dataOffset, dataSize);",
                        "            WebOverlay_Swap16(cameraData, dataSize);",
                        f"            {symbol}[i].bgCamFuncData = (Vec3s*)cameraData;",
                        "        }",
                        "    }",
                    ]
                elif kind == "collision_water":
                    loader_lines += [
                        f"    for (size_t i = 0; i < {int(item['count'])}U; i++) {{",
                        f"        WebOverlay_Swap16((u8*)&{symbol}[i], 10U);",
                        f"        WebOverlay_Swap32((u8*)&{symbol}[i] + 12U, 4U);",
                        "    }",
                    ]
            else:
                offset = int(item["offset"])
                loader_lines.append(f"    if (sizeof({symbol}) != 0x{size:X}U) return -11;")
                loader_lines.append(
                    f"    memcpy({symbol}, overlayData + 0x{offset:X}U, 0x{size:X}U);"
                )
                if kind == "swap16":
                    loader_lines.append(f"    WebOverlay_Swap16({symbol}, sizeof({symbol}));")
                elif kind == "swap32":
                    loader_lines.append(f"    WebOverlay_Swap32({symbol}, sizeof({symbol}));")
                elif kind == "vtx":
                    loader_lines.append(f"    WebOverlay_SwapVtx({symbol}, sizeof({symbol}));")
        loader_lines += [
            "    return 0;",
            "}",
            "",
        ]

        generated_source = source_root / source_rel
        generated_source.parent.mkdir(parents=True, exist_ok=True)
        generated_source.write_text(source_text + "\n" + "\n".join(loader_lines), encoding="utf-8")
        prepared_sources.append(source_rel)
        loaders.append((function, index, appended_assets))

    aggregator = source_root / "web/port/web_overlay_asset_loaders.c"
    aggregator.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "#include <stddef.h>",
        "#include <string.h>",
        "#include \"ultra64.h\"",
        "",
        "extern void* WebDmaMgr_LoadOverlay(size_t index, size_t* outSize);",
        "extern void WebDmaMgr_FreeOverlay(void* data);",
        "",
        "u16 WebOverlay_ReadBE16(const u8* data) { return (u16)(((u16)data[0] << 8) | data[1]); }",
        "u32 WebOverlay_ReadBE32(const u8* data) { return ((u32)data[0] << 24) | ((u32)data[1] << 16) | ((u32)data[2] << 8) | data[3]; }",
        "static u16 WebOverlay_SwapValue16(u16 value) { return (u16)((value << 8) | (value >> 8)); }",
        "void WebOverlay_Swap16(void* data, size_t size) {",
        "    u16* words = (u16*)data;",
        "    size_t i;",
        "    for (i = 0; i < size / sizeof(u16); i++) words[i] = WebOverlay_SwapValue16(words[i]);",
        "}",
        "void WebOverlay_Swap32(void* data, size_t size) {",
        "    u32* words = (u32*)data;",
        "    size_t i;",
        "    for (i = 0; i < size / sizeof(u32); i++) {",
        "        u32 value = words[i];",
        "        words[i] = (value << 24) | ((value << 8) & 0x00FF0000U) |",
        "                   ((value >> 8) & 0x0000FF00U) | (value >> 24);",
        "    }",
        "}",
        "void WebOverlay_SwapVtx(void* data, size_t size) {",
        "    u8* bytes = (u8*)data;",
        "    size_t vertex;",
        "    for (vertex = 0; vertex + 16U <= size; vertex += 16U) {",
        "        size_t field;",
        "        for (field = 0; field < 12U; field += 2U) {",
        "            u8 temp = bytes[vertex + field];",
        "            bytes[vertex + field] = bytes[vertex + field + 1U];",
        "            bytes[vertex + field + 1U] = temp;",
        "        }",
        "    }",
        "}",
        "",
    ]
    grouped: dict[int, list[tuple[str, list[dict[str, object]]]]] = {}
    for function, index, assets in loaders:
        grouped.setdefault(index, []).append((function, assets))
    for entries in grouped.values():
        for function, _ in entries:
            lines.append(f"extern s32 {function}(const u8* overlayData, size_t overlaySize);")
    lines += [
        "",
        "s32 WebAssets_LoadAllOverlayStatics(void) {",
        "    static s32 loaded;",
        "    s32 failures = 0;",
        "    if (loaded) return 0;",
    ]
    for index, entries in sorted(grouped.items()):
        max_end = max(
            int(item["offset"]) + int(item["size"])
            for _, assets in entries
            for item in assets
        )
        lines += [
            "    {",
            "        size_t overlaySize = 0;",
            f"        u8* overlayData = (u8*)WebDmaMgr_LoadOverlay({index}, &overlaySize);",
            "        s32 overlayFailed = 0;",
            "        if (overlayData == NULL || overlaySize < 0x%XU) {" % max_end,
            "            overlayFailed = 1;",
            "        } else {",
        ]
        for function, _ in entries:
            lines.append(f"            if ({function}(overlayData, overlaySize) != 0) overlayFailed = 1;")
        lines += [
            "        }",
            "        if (overlayData != NULL) WebDmaMgr_FreeOverlay(overlayData);",
            "        if (overlayFailed) failures++;",
            "    }",
        ]
    lines += [
        "    if (failures == 0) loaded = 1;",
        "    return failures;",
        "}",
        "",
        "size_t WebAssets_GetOverlayLoaderCount(void) {",
        f"    return {len(grouped)}U;",
        "}",
        "",
    ]
    aggregator.write_text("\n".join(lines), encoding="utf-8")
    print(f"Prepared {len(prepared_sources)} original overlay sources with {sum(len(x[2]) for x in loaders)} ROM-backed resources.")
    print(f"Generated aggregate loader: {aggregator}")
    return prepared_sources


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", default="gc-eu-mq")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    prepare(ROOT, args.output, args.version)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
,
    re.MULTILINE,
)
SINGLE_DECL_RE = re.compile(
    r'(?:static\s+)?(?:const\s+)?(?P<type>[A-Za-z_]\w*)\s+'
    r'(?P<name>[A-Za-z_]\w*)\s*=\s*\{\s*
TYPE_SIZES = {
    "Gfx": 8,
    "Vtx": 16,
    "Mtx": 64,
    "u8": 1,
    "s8": 1,
    "u16": 2,
    "s16": 2,
    "u32": 4,
    "s32": 4,
    "u64": 8,
    "s64": 8,
}

def load_segment_indices(csv_path: Path) -> dict[str, int]:
    result: dict[str, int] = {}
    with csv_path.open(newline="", encoding="utf-8") as stream:
        for index, row in enumerate(csv.DictReader(stream)):
            name = (row.get("Name") or "").strip()
            if name:
                result[name] = index
    return result


def find_resource(xml_path: Path, overlay: str, resource_name: str) -> ET.Element:
    if not xml_path.is_file():
        raise RuntimeError(f"Missing original XML descriptor for {overlay}: {xml_path}")
    document = ET.parse(xml_path).getroot()
    file_node = next(
        (node for node in document.iter("File") if node.attrib.get("Name") == overlay),
        None,
    )
    if file_node is None:
        raise RuntimeError(f"{xml_path} has no File Name={overlay}")
    resource = next(
        (node for node in list(file_node) if node.attrib.get("Name") == resource_name),
        None,
    )
    if resource is None:
        raise RuntimeError(f"{xml_path} has no resource named {resource_name}")
    return resource


def resource_size(resource: ET.Element, c_type: str, declared_count: str) -> tuple[int, int, str]:
    tag = resource.tag
    if tag == "Texture":
        width = int(resource.attrib["Width"], 0)
        height = int(resource.attrib["Height"], 0)
        bits_match = re.search(r"(\d+)$", resource.attrib["Format"])
        if bits_match is None:
            raise RuntimeError(f"Unknown texture format {resource.attrib['Format']}")
        bits_per_pixel = int(bits_match.group(1))
        total_bits = width * height * bits_per_pixel
        if total_bits % 8:
            raise RuntimeError(f"Unaligned texture size for {resource.attrib['Name']}")
        size = total_bits // 8
        if c_type not in TYPE_SIZES or size % TYPE_SIZES[c_type]:
            raise RuntimeError(f"Texture {resource.attrib['Name']} type {c_type} does not match {size} bytes")
        return size, size // TYPE_SIZES[c_type], "bytes"

    if tag == "Array":
        count = int(resource.attrib["Count"], 0)
        child = next(iter(list(resource)), None)
        child_type = child.tag if child is not None else c_type
        if child_type != c_type:
            raise RuntimeError(
                f"Array {resource.attrib['Name']} uses XML element {child_type} but C type {c_type}"
            )
        element_size = TYPE_SIZES.get(c_type)
        if element_size is None:
            raise RuntimeError(f"Unsupported array element type {c_type}")
        kind = {"Vtx": "vtx", "Mtx": "swap16", "Gfx": "swap32"}.get(c_type, "swap16" if element_size == 2 else "swap32" if element_size == 4 else "bytes")
        return count * element_size, count, kind

    if tag == "DList":
        if c_type != "Gfx":
            raise RuntimeError(f"Display list {resource.attrib['Name']} is declared as {c_type}, not Gfx")
        if not declared_count.isdigit():
            raise RuntimeError(f"Display list {resource.attrib['Name']} needs a fixed C array length")
        count = int(declared_count)
        return count * TYPE_SIZES["Gfx"], count, "swap32"

    if tag == "Mtx":
        if c_type != "Mtx":
            raise RuntimeError(f"Matrix {resource.attrib['Name']} is declared as {c_type}, not Mtx")
        count = int(declared_count) if declared_count.isdigit() else 1
        return count * TYPE_SIZES["Mtx"], count, "swap16"

    raise RuntimeError(
        f"Unsupported included resource type {tag} for {resource.attrib.get('Name', '?')}"
    )


def make_placeholder(c_type: str, count: int, is_unsized: bool) -> str:
    if c_type in {"Gfx", "Vtx", "Mtx"}:
        entries = count if is_unsized else 1
        return "\n".join("{0}," for _ in range(entries)) + "\n"
    return "0,\n"


def function_name(source_path: str) -> str:
    return "WebAssets_Load_" + re.sub(r"[^A-Za-z0-9_]", "_", source_path)


def prepare(root: Path, output: Path, version: str) -> list[str]:
    segment_csv = root / "baseroms" / version / "segments.csv"
    segments = load_segment_indices(segment_csv)
    stub_root = output / "asset_stubs"
    source_root = output / "generated_sources"
    overlay_sources = sorted((root / "src/overlays").rglob("*.c"))
    loaders: list[tuple[str, int, list[dict[str, object]]]] = []
    prepared_sources: list[str] = []

    for source_path in overlay_sources:
        source_rel = source_path.relative_to(root).as_posix()
        if source_rel.endswith(".inc.c"):
            continue
        source_text = source_path.read_text(encoding="utf-8")
        include_matches = list(INCLUDE_RE.finditer(source_text))
        if not include_matches:
            continue

        appended_assets: list[dict[str, object]] = []
        for include_match in include_matches:
            overlay = include_match.group("overlay")
            include_path = include_match.group("path")
            include_file = include_match.group("file") + ".inc.c"
            resource_name = include_file.removesuffix(".inc.c").split(".", 1)[0]
            xml_path = root / "assets" / "xml" / "overlays" / f"{overlay}.xml"
            resource = find_resource(xml_path, overlay, resource_name)

            prefix = source_text[: include_match.start()]
            declarations = list(DECL_RE.finditer(prefix))
            declaration = declarations[-1] if declarations else None
            if declaration is None:
                raise RuntimeError(f"Cannot match an array declaration for {include_path} in {source_rel}")
            c_type = declaration.group("type")
            symbol = declaration.group("name")
            declared_count = declaration.group("count").strip()
            if symbol != resource_name:
                raise RuntimeError(
                    f"Include {include_path} is inside declaration for {symbol}, expected {resource_name}"
                )

            size, count, kind = resource_size(resource, c_type, declared_count)
            offset = int(resource.attrib["Offset"], 0)
            stub_path = stub_root / include_path
            stub_path.parent.mkdir(parents=True, exist_ok=True)
            unsized = declared_count == ""
            stub_path.write_text(make_placeholder(c_type, count, unsized), encoding="utf-8")

            appended_assets.append(
                {
                    "symbol": symbol,
                    "offset": offset,
                    "size": size,
                    "kind": kind,
                    "count": count,
                }
            )

        overlay = include_matches[0].group("overlay")
        if any(match.group("overlay") != overlay for match in include_matches):
            raise RuntimeError(f"One C source references more than one overlay: {source_rel}")
        if overlay not in segments:
            raise RuntimeError(f"{overlay} is missing from {segment_csv}")
        index = segments[overlay]
        function = function_name(source_rel)

        loader_lines = [
            "",
            "/* Generated ROM-backed initializer for this original overlay source. */",
            "#include <stddef.h>",
            "#include <string.h>",
            "extern void WebOverlay_Swap16(void* data, size_t size);",
            "extern void WebOverlay_Swap32(void* data, size_t size);",
            "extern void WebOverlay_SwapVtx(void* data, size_t size);",
            f"s32 {function}(const u8* overlayData, size_t overlaySize) {{",
            "    if (overlayData == NULL) return -1;",
        ]
        required_end = max(int(item["offset"]) + int(item["size"]) for item in appended_assets)
        loader_lines.append(f"    if (overlaySize < 0x{required_end:X}U) return -2;")
        for item in appended_assets:
            symbol = str(item["symbol"])
            offset = int(item["offset"])
            size = int(item["size"])
            loader_lines.append(f"    if (sizeof({symbol}) != 0x{size:X}U) return -3;")
            loader_lines.append(
                f"    memcpy({symbol}, overlayData + 0x{offset:X}U, 0x{size:X}U);"
            )
            kind = str(item["kind"])
            if kind == "swap16":
                loader_lines.append(f"    WebOverlay_Swap16({symbol}, sizeof({symbol}));")
            elif kind == "swap32":
                loader_lines.append(f"    WebOverlay_Swap32({symbol}, sizeof({symbol}));")
            elif kind == "vtx":
                loader_lines.append(f"    WebOverlay_SwapVtx({symbol}, sizeof({symbol}));")
        loader_lines += [
            "    return 0;",
            "}",
            "",
        ]

        generated_source = source_root / source_rel
        generated_source.parent.mkdir(parents=True, exist_ok=True)
        generated_source.write_text(source_text + "\n" + "\n".join(loader_lines), encoding="utf-8")
        prepared_sources.append(source_rel)
        loaders.append((function, index, appended_assets))

    aggregator = source_root / "web/port/web_overlay_asset_loaders.c"
    aggregator.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "#include <stddef.h>",
        "#include <string.h>",
        "#include \"ultra64.h\"",
        "",
        "extern void* WebDmaMgr_LoadOverlay(size_t index, size_t* outSize);",
        "extern void WebDmaMgr_FreeOverlay(void* data);",
        "",
        "static u16 WebOverlay_SwapValue16(u16 value) { return (u16)((value << 8) | (value >> 8)); }",
        "void WebOverlay_Swap16(void* data, size_t size) {",
        "    u16* words = (u16*)data;",
        "    size_t i;",
        "    for (i = 0; i < size / sizeof(u16); i++) words[i] = WebOverlay_SwapValue16(words[i]);",
        "}",
        "void WebOverlay_Swap32(void* data, size_t size) {",
        "    u32* words = (u32*)data;",
        "    size_t i;",
        "    for (i = 0; i < size / sizeof(u32); i++) {",
        "        u32 value = words[i];",
        "        words[i] = (value << 24) | ((value << 8) & 0x00FF0000U) |",
        "                   ((value >> 8) & 0x0000FF00U) | (value >> 24);",
        "    }",
        "}",
        "void WebOverlay_SwapVtx(void* data, size_t size) {",
        "    u8* bytes = (u8*)data;",
        "    size_t vertex;",
        "    for (vertex = 0; vertex + 16U <= size; vertex += 16U) {",
        "        size_t field;",
        "        for (field = 0; field < 12U; field += 2U) {",
        "            u8 temp = bytes[vertex + field];",
        "            bytes[vertex + field] = bytes[vertex + field + 1U];",
        "            bytes[vertex + field + 1U] = temp;",
        "        }",
        "    }",
        "}",
        "",
    ]
    grouped: dict[int, list[tuple[str, list[dict[str, object]]]]] = {}
    for function, index, assets in loaders:
        grouped.setdefault(index, []).append((function, assets))
    for entries in grouped.values():
        for function, _ in entries:
            lines.append(f"extern s32 {function}(const u8* overlayData, size_t overlaySize);")
    lines += [
        "",
        "s32 WebAssets_LoadAllOverlayStatics(void) {",
        "    static s32 loaded;",
        "    s32 failures = 0;",
        "    if (loaded) return 0;",
    ]
    for index, entries in sorted(grouped.items()):
        max_end = max(
            int(item["offset"]) + int(item["size"])
            for _, assets in entries
            for item in assets
        )
        lines += [
            "    {",
            "        size_t overlaySize = 0;",
            f"        u8* overlayData = (u8*)WebDmaMgr_LoadOverlay({index}, &overlaySize);",
            "        s32 overlayFailed = 0;",
            "        if (overlayData == NULL || overlaySize < 0x%XU) {" % max_end,
            "            overlayFailed = 1;",
            "        } else {",
        ]
        for function, _ in entries:
            lines.append(f"            if ({function}(overlayData, overlaySize) != 0) overlayFailed = 1;")
        lines += [
            "        }",
            "        if (overlayData != NULL) WebDmaMgr_FreeOverlay(overlayData);",
            "        if (overlayFailed) failures++;",
            "    }",
        ]
    lines += [
        "    if (failures == 0) loaded = 1;",
        "    return failures;",
        "}",
        "",
        "size_t WebAssets_GetOverlayLoaderCount(void) {",
        f"    return {len(grouped)}U;",
        "}",
        "",
    ]
    aggregator.write_text("\n".join(lines), encoding="utf-8")
    print(f"Prepared {len(prepared_sources)} original overlay sources with {sum(len(x[2]) for x in loaders)} ROM-backed resources.")
    print(f"Generated aggregate loader: {aggregator}")
    return prepared_sources


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", default="gc-eu-mq")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    prepare(ROOT, args.output, args.version)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
,
    re.MULTILINE,
)

COLLISION_CHILDREN = {
    "VtxList": ("Vec3s", 0x10, "collision_vtx"),
    "PolyList": ("CollisionPoly", 0x18, "collision_poly"),
    "SurfaceTypes": ("SurfaceType", 0x1C, "collision_surface"),
    "BgCamList": ("BgCamInfo", 0x20, "collision_bgcam"),
    "WaterBoxes": ("WaterBox", 0x28, "collision_water"),
}

COLLISION_TYPE_SIZES = {
    "Vec3s": 6,
    "CollisionPoly": 0x10,
    "SurfaceType": 8,
    "BgCamInfo": 8,
    "WaterBox": 0x10,
}

COLLISION_CHILD_KINDS = {value[2] for value in COLLISION_CHILDREN.values()}

TYPE_SIZES = {
    "Gfx": 8,
    "Vtx": 16,
    "Mtx": 64,
    "u8": 1,
    "s8": 1,
    "u16": 2,
    "s16": 2,
    "u32": 4,
    "s32": 4,
    "u64": 8,
    "s64": 8,
}

def load_segment_indices(csv_path: Path) -> dict[str, int]:
    result: dict[str, int] = {}
    with csv_path.open(newline="", encoding="utf-8") as stream:
        for index, row in enumerate(csv.DictReader(stream)):
            name = (row.get("Name") or "").strip()
            if name:
                result[name] = index
    return result


def find_resource(xml_path: Path, overlay: str, resource_name: str) -> ET.Element:
    if not xml_path.is_file():
        raise RuntimeError(f"Missing original XML descriptor for {overlay}: {xml_path}")
    document = ET.parse(xml_path).getroot()
    file_node = next(
        (node for node in document.iter("File") if node.attrib.get("Name") == overlay),
        None,
    )
    if file_node is None:
        raise RuntimeError(f"{xml_path} has no File Name={overlay}")
    resource = next(
        (node for node in list(file_node) if node.attrib.get("Name") == resource_name),
        None,
    )
    if resource is None:
        raise RuntimeError(f"{xml_path} has no resource named {resource_name}")
    return resource


def resource_size(resource: ET.Element, c_type: str, declared_count: str) -> tuple[int, int, str]:
    tag = resource.tag
    if tag == "Texture":
        width = int(resource.attrib["Width"], 0)
        height = int(resource.attrib["Height"], 0)
        bits_match = re.search(r"(\d+)$", resource.attrib["Format"])
        if bits_match is None:
            raise RuntimeError(f"Unknown texture format {resource.attrib['Format']}")
        bits_per_pixel = int(bits_match.group(1))
        total_bits = width * height * bits_per_pixel
        if total_bits % 8:
            raise RuntimeError(f"Unaligned texture size for {resource.attrib['Name']}")
        size = total_bits // 8
        if c_type not in TYPE_SIZES or size % TYPE_SIZES[c_type]:
            raise RuntimeError(f"Texture {resource.attrib['Name']} type {c_type} does not match {size} bytes")
        return size, size // TYPE_SIZES[c_type], "bytes"

    if tag == "Array":
        count = int(resource.attrib["Count"], 0)
        child = next(iter(list(resource)), None)
        child_type = child.tag if child is not None else c_type
        if child_type != c_type:
            raise RuntimeError(
                f"Array {resource.attrib['Name']} uses XML element {child_type} but C type {c_type}"
            )
        element_size = TYPE_SIZES.get(c_type)
        if element_size is None:
            raise RuntimeError(f"Unsupported array element type {c_type}")
        kind = {"Vtx": "vtx", "Mtx": "swap16", "Gfx": "swap32"}.get(c_type, "swap16" if element_size == 2 else "swap32" if element_size == 4 else "bytes")
        return count * element_size, count, kind

    if tag == "DList":
        if c_type != "Gfx":
            raise RuntimeError(f"Display list {resource.attrib['Name']} is declared as {c_type}, not Gfx")
        if not declared_count.isdigit():
            raise RuntimeError(f"Display list {resource.attrib['Name']} needs a fixed C array length")
        count = int(declared_count)
        return count * TYPE_SIZES["Gfx"], count, "swap32"

    if tag == "Mtx":
        if c_type != "Mtx":
            raise RuntimeError(f"Matrix {resource.attrib['Name']} is declared as {c_type}, not Mtx")
        count = int(declared_count) if declared_count.isdigit() else 1
        return count * TYPE_SIZES["Mtx"], count, "swap16"

    raise RuntimeError(
        f"Unsupported included resource type {tag} for {resource.attrib.get('Name', '?')}"
    )


def make_placeholder(c_type: str, count: int, is_unsized: bool) -> str:
    if c_type in {"Gfx", "Vtx", "Mtx"}:
        entries = count if is_unsized else 1
        return "\n".join("{0}," for _ in range(entries)) + "\n"
    return "0,\n"


def function_name(source_path: str) -> str:
    return "WebAssets_Load_" + re.sub(r"[^A-Za-z0-9_]", "_", source_path)


def prepare(root: Path, output: Path, version: str) -> list[str]:
    segment_csv = root / "baseroms" / version / "segments.csv"
    segments = load_segment_indices(segment_csv)
    stub_root = output / "asset_stubs"
    source_root = output / "generated_sources"
    overlay_sources = sorted((root / "src/overlays").rglob("*.c"))
    loaders: list[tuple[str, int, list[dict[str, object]]]] = []
    prepared_sources: list[str] = []

    for source_path in overlay_sources:
        source_rel = source_path.relative_to(root).as_posix()
        if source_rel.endswith(".inc.c"):
            continue
        source_text = source_path.read_text(encoding="utf-8")
        include_matches = list(INCLUDE_RE.finditer(source_text))
        if not include_matches:
            continue

        appended_assets: list[dict[str, object]] = []
        for include_match in include_matches:
            overlay = include_match.group("overlay")
            include_path = include_match.group("path")
            include_file = include_match.group("file") + ".inc.c"
            resource_name = include_file.removesuffix(".inc.c").split(".", 1)[0]
            xml_path = root / "assets" / "xml" / "overlays" / f"{overlay}.xml"
            resource = find_resource(xml_path, overlay, resource_name)

            prefix = source_text[: include_match.start()]
            declarations = list(DECL_RE.finditer(prefix))
            declaration = declarations[-1] if declarations else None
            if declaration is None:
                raise RuntimeError(f"Cannot match an array declaration for {include_path} in {source_rel}")
            c_type = declaration.group("type")
            symbol = declaration.group("name")
            declared_count = declaration.group("count").strip()
            if symbol != resource_name:
                raise RuntimeError(
                    f"Include {include_path} is inside declaration for {symbol}, expected {resource_name}"
                )

            size, count, kind = resource_size(resource, c_type, declared_count)
            offset = int(resource.attrib["Offset"], 0)
            stub_path = stub_root / include_path
            stub_path.parent.mkdir(parents=True, exist_ok=True)
            unsized = declared_count == ""
            stub_path.write_text(make_placeholder(c_type, count, unsized), encoding="utf-8")

            appended_assets.append(
                {
                    "symbol": symbol,
                    "offset": offset,
                    "size": size,
                    "kind": kind,
                    "count": count,
                }
            )

        overlay = include_matches[0].group("overlay")
        if any(match.group("overlay") != overlay for match in include_matches):
            raise RuntimeError(f"One C source references more than one overlay: {source_rel}")
        if overlay not in segments:
            raise RuntimeError(f"{overlay} is missing from {segment_csv}")
        index = segments[overlay]
        function = function_name(source_rel)

        loader_lines = [
            "",
            "/* Generated ROM-backed initializer for this original overlay source. */",
            "#include <stddef.h>",
            "#include <string.h>",
            "extern void WebOverlay_Swap16(void* data, size_t size);",
            "extern void WebOverlay_Swap32(void* data, size_t size);",
            "extern void WebOverlay_SwapVtx(void* data, size_t size);",
            f"s32 {function}(const u8* overlayData, size_t overlaySize) {{",
            "    if (overlayData == NULL) return -1;",
        ]
        required_end = max(int(item["offset"]) + int(item["size"]) for item in appended_assets)
        loader_lines.append(f"    if (overlaySize < 0x{required_end:X}U) return -2;")
        for item in appended_assets:
            symbol = str(item["symbol"])
            offset = int(item["offset"])
            size = int(item["size"])
            loader_lines.append(f"    if (sizeof({symbol}) != 0x{size:X}U) return -3;")
            loader_lines.append(
                f"    memcpy({symbol}, overlayData + 0x{offset:X}U, 0x{size:X}U);"
            )
            kind = str(item["kind"])
            if kind == "swap16":
                loader_lines.append(f"    WebOverlay_Swap16({symbol}, sizeof({symbol}));")
            elif kind == "swap32":
                loader_lines.append(f"    WebOverlay_Swap32({symbol}, sizeof({symbol}));")
            elif kind == "vtx":
                loader_lines.append(f"    WebOverlay_SwapVtx({symbol}, sizeof({symbol}));")
        loader_lines += [
            "    return 0;",
            "}",
            "",
        ]

        generated_source = source_root / source_rel
        generated_source.parent.mkdir(parents=True, exist_ok=True)
        generated_source.write_text(source_text + "\n" + "\n".join(loader_lines), encoding="utf-8")
        prepared_sources.append(source_rel)
        loaders.append((function, index, appended_assets))

    aggregator = source_root / "web/port/web_overlay_asset_loaders.c"
    aggregator.parent.mkdir(parents=True, exist_ok=True)
    lines = [
        "#include <stddef.h>",
        "#include <string.h>",
        "#include \"ultra64.h\"",
        "",
        "extern void* WebDmaMgr_LoadOverlay(size_t index, size_t* outSize);",
        "extern void WebDmaMgr_FreeOverlay(void* data);",
        "",
        "static u16 WebOverlay_SwapValue16(u16 value) { return (u16)((value << 8) | (value >> 8)); }",
        "void WebOverlay_Swap16(void* data, size_t size) {",
        "    u16* words = (u16*)data;",
        "    size_t i;",
        "    for (i = 0; i < size / sizeof(u16); i++) words[i] = WebOverlay_SwapValue16(words[i]);",
        "}",
        "void WebOverlay_Swap32(void* data, size_t size) {",
        "    u32* words = (u32*)data;",
        "    size_t i;",
        "    for (i = 0; i < size / sizeof(u32); i++) {",
        "        u32 value = words[i];",
        "        words[i] = (value << 24) | ((value << 8) & 0x00FF0000U) |",
        "                   ((value >> 8) & 0x0000FF00U) | (value >> 24);",
        "    }",
        "}",
        "void WebOverlay_SwapVtx(void* data, size_t size) {",
        "    u8* bytes = (u8*)data;",
        "    size_t vertex;",
        "    for (vertex = 0; vertex + 16U <= size; vertex += 16U) {",
        "        size_t field;",
        "        for (field = 0; field < 12U; field += 2U) {",
        "            u8 temp = bytes[vertex + field];",
        "            bytes[vertex + field] = bytes[vertex + field + 1U];",
        "            bytes[vertex + field + 1U] = temp;",
        "        }",
        "    }",
        "}",
        "",
    ]
    grouped: dict[int, list[tuple[str, list[dict[str, object]]]]] = {}
    for function, index, assets in loaders:
        grouped.setdefault(index, []).append((function, assets))
    for entries in grouped.values():
        for function, _ in entries:
            lines.append(f"extern s32 {function}(const u8* overlayData, size_t overlaySize);")
    lines += [
        "",
        "s32 WebAssets_LoadAllOverlayStatics(void) {",
        "    static s32 loaded;",
        "    s32 failures = 0;",
        "    if (loaded) return 0;",
    ]
    for index, entries in sorted(grouped.items()):
        max_end = max(
            int(item["offset"]) + int(item["size"])
            for _, assets in entries
            for item in assets
        )
        lines += [
            "    {",
            "        size_t overlaySize = 0;",
            f"        u8* overlayData = (u8*)WebDmaMgr_LoadOverlay({index}, &overlaySize);",
            "        s32 overlayFailed = 0;",
            "        if (overlayData == NULL || overlaySize < 0x%XU) {" % max_end,
            "            overlayFailed = 1;",
            "        } else {",
        ]
        for function, _ in entries:
            lines.append(f"            if ({function}(overlayData, overlaySize) != 0) overlayFailed = 1;")
        lines += [
            "        }",
            "        if (overlayData != NULL) WebDmaMgr_FreeOverlay(overlayData);",
            "        if (overlayFailed) failures++;",
            "    }",
        ]
    lines += [
        "    if (failures == 0) loaded = 1;",
        "    return failures;",
        "}",
        "",
        "size_t WebAssets_GetOverlayLoaderCount(void) {",
        f"    return {len(grouped)}U;",
        "}",
        "",
    ]
    aggregator.write_text("\n".join(lines), encoding="utf-8")
    print(f"Prepared {len(prepared_sources)} original overlay sources with {sum(len(x[2]) for x in loaders)} ROM-backed resources.")
    print(f"Generated aggregate loader: {aggregator}")
    return prepared_sources


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", default="gc-eu-mq")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    prepare(ROOT, args.output, args.version)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
