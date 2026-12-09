#!/usr/bin/env python3
"""Prepare original overlay C sources for a ROM-backed WebAssembly build.

Missing .inc.c files are not replaced with made-up game data. For compilation,
this script creates correctly-sized zero initializers in the temporary build
directory, then appends loaders that overwrite those arrays from the user's
local ROM overlay bytes before the original game starts.
"""
from __future__ import annotations

import argparse
import ast
import csv
from pathlib import Path
import re
import xml.etree.ElementTree as ET

import yaml

ROOT = Path(__file__).resolve().parents[1]

INCLUDE_RE = re.compile(
    r'^[ \t]*#include[ \t]+"(?P<path>assets/(?P<asset_kind>overlays|code)/(?P<overlay>[^/]+)/(?P<file>[^"]+?)(?P<suffix>\.inc\.c|\.c))"',
    re.MULTILINE,
)
DECL_RE = re.compile(
    r'(?:static\s+)?(?:const\s+)?(?P<type>[A-Za-z_]\w*)\s+'
    r'(?P<name>[A-Za-z_]\w*)\s*\[\s*(?P<count>[^\]]*)\s*\]\s*=\s*\{\s*',
    re.MULTILINE,
)
SINGLE_DECL_RE = re.compile(
    r'(?:static\s+)?(?:const\s+)?(?P<type>[A-Za-z_]\w*)\s+'
    r'(?P<name>[A-Za-z_]\w*)\s*=\s*\{\s*',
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

# Both bg-camera indexes and water-box camera indexes occupy the low 8 bits.
MAX_BG_CAM_INFOS = 0x100

# Maximum static storage reserved for a DList that is the final described
# resource in an overlay. Earlier DLists use the span up to the next XML asset.
DEFAULT_DLIST_STORAGE_BYTES = 0x4000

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



def load_preprocessor_macros(root: Path, version: str) -> dict[str, int]:
    version_header = (root / "include" / "versions.h").read_text(encoding="utf-8")
    macros = {
        name: int(value, 0)
        for name, value in re.findall(
            r"^\s*#\s*define\s+([A-Za-z_]\w*)\s+([0-9]+)\b",
            version_header,
            re.MULTILINE,
        )
    }
    version_macro = version.upper().replace("-", "_")
    if version_macro not in macros:
        raise RuntimeError(f"Cannot resolve OOT_VERSION macro for {version}")
    pal_versions = {
        "PAL_1_0",
        "PAL_1_1",
        "GC_EU",
        "GC_EU_MQ",
        "GC_EU_DBG_2",
        "GC_EU_DBG",
        "GC_EU_MQ_DBG",
    }
    macros.update({
        "OOT_VERSION": macros[version_macro],
        # These are selected conditionally in versions.h. The simple numeric
        # define scan above sees both sides of each #if, so set the resolved
        # values explicitly for the selected ROM version.
        "OOT_PAL": int(version_macro in pal_versions),
        "OOT_NTSC": int(version_macro not in pal_versions),
        "OOT_PAL_N64": int(version_macro in {"PAL_1_0", "PAL_1_1"}),
        "PLATFORM_N64": 0,
        "PLATFORM_GC": 0,
        "PLATFORM_IQUE": 0,
        "PLATFORM_WEB": 1,
        "DEBUG_FEATURES": 0,
        "NON_MATCHING": 1,
        "AVOID_UB": 1,
        "_LANGUAGE_C": 1,
        "__GNUC__": 1,
        "__STDC__": 1,
    })
    return macros


def evaluate_preprocessor_condition(expression: str, macros: dict[str, int]) -> bool:
    expression = re.sub(r"/\*.*?\*/|//.*", "", expression).strip()
    expression = re.sub(
        r"\bdefined\s*\(\s*([A-Za-z_]\w*)\s*\)",
        lambda match: "1" if match.group(1) in macros else "0",
        expression,
    )
    expression = re.sub(
        r"\bdefined\s+([A-Za-z_]\w*)",
        lambda match: "1" if match.group(1) in macros else "0",
        expression,
    )
    expression = re.sub(
        r"\b[A-Za-z_]\w*\b",
        lambda match: str(macros.get(match.group(0), 0)),
        expression,
    )
    expression = expression.replace("&&", " and ").replace("||", " or ")
    expression = re.sub(r"!(?!=)", " not ", expression)
    expression = expression.strip()
    if not expression:
        return False
    if not re.fullmatch(r"[0-9a-fA-FxXbBoO_ ()<>=!&|+*/%~.\-andornot]+", expression):
        raise RuntimeError(f"Unsupported C preprocessor expression: {expression}")
    try:
        return bool(eval(expression, {"__builtins__": {}}, {}))
    except Exception as exc:
        raise RuntimeError(f"Cannot evaluate C preprocessor expression: {expression}") from exc


def active_include_line_starts(source_text: str, macros: dict[str, int]) -> set[int]:
    active = True
    # Frames contain (parent-active, any-branch-taken, saw-else).
    stack: list[list[object]] = []
    active_starts: set[int] = set()
    offset = 0

    for line in source_text.splitlines(keepends=True):
        directive = re.match(r"^\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)$", line)
        if directive is not None:
            kind = directive.group(1)
            expression = directive.group(2).strip()
            if kind in {"if", "ifdef", "ifndef"}:
                parent_active = active
                if kind == "ifdef":
                    condition = expression.split()[0] in macros
                elif kind == "ifndef":
                    condition = expression.split()[0] not in macros
                else:
                    condition = evaluate_preprocessor_condition(expression, macros)
                stack.append([parent_active, bool(condition), False])
                active = parent_active and bool(condition)
            elif kind == "elif":
                if not stack:
                    raise RuntimeError("Unexpected #elif while preparing overlay sources")
                parent_active, taken, saw_else = stack[-1]
                if saw_else:
                    raise RuntimeError("Unexpected #elif after #else while preparing overlay sources")
                condition = False if taken else evaluate_preprocessor_condition(expression, macros)
                stack[-1][1] = bool(taken) or bool(condition)
                active = bool(parent_active) and bool(condition)
            elif kind == "else":
                if not stack:
                    raise RuntimeError("Unexpected #else while preparing overlay sources")
                parent_active, taken, saw_else = stack[-1]
                if saw_else:
                    raise RuntimeError("Duplicate #else while preparing overlay sources")
                stack[-1][2] = True
                active = bool(parent_active) and not bool(taken)
                stack[-1][1] = True
            elif kind == "endif":
                if not stack:
                    raise RuntimeError("Unexpected #endif while preparing overlay sources")
                parent_active, _, _ = stack.pop()
                active = bool(parent_active)
        elif active and INCLUDE_RE.search(line):
            active_starts.add(offset)

        offset += len(line)

    if stack:
        raise RuntimeError("Unclosed #if in original overlay source")
    return active_starts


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


def dlist_storage_capacity(file_node: ET.Element, resource: ET.Element) -> int:
    """Return a safe, 8-byte-aligned upper bound for a ROM-backed display list."""
    offset = int(resource.attrib["Offset"], 0)
    following_offsets = [
        int(candidate.attrib["Offset"], 0)
        for candidate in list(file_node)
        if candidate is not resource
        and "Offset" in candidate.attrib
        and int(candidate.attrib["Offset"], 0) > offset
    ]
    capacity = min(following_offsets) - offset if following_offsets else DEFAULT_DLIST_STORAGE_BYTES
    capacity -= capacity % TYPE_SIZES["Gfx"]
    if capacity < TYPE_SIZES["Gfx"]:
        raise RuntimeError(
            f"Display list {resource.attrib.get('Name', '?')} has no room for a Gfx command"
        )
    return capacity


def resource_size(
    resource: ET.Element, c_type: str, declared_count: str, dlist_capacity: int | None = None
) -> tuple[int, int, str]:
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
        # Scalar is the XML descriptor's generic numeric element. The C
        # declaration remains authoritative for element width and byte order;
        # e.g. scalar data may legitimately be exposed as an s16 array.
        if child_type not in (c_type, "Scalar"):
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
            if dlist_capacity is None:
                raise RuntimeError(f"No static storage bound for display list {resource.attrib['Name']}")
            count = dlist_capacity // TYPE_SIZES["Gfx"]
            return count * TYPE_SIZES["Gfx"], count, "dlist_static"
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


def build_full_overlay_asset_stub(
    output: Path, include_path: str, xml_path: Path, overlay: str
) -> list[dict[str, object]]:
    """Create definitions and ROM-loader metadata for a generated overlay .c include.

    CI has no baserom from which to extract the generated .c file. This temporary
    include defines correctly typed storage; the appended loader fills it from
    the user's own ROM at runtime.
    """
    if not xml_path.is_file():
        raise RuntimeError(f"Missing original XML descriptor for {overlay}: {xml_path}")
    document = ET.parse(xml_path).getroot()
    file_node = next(
        (node for node in document.iter("File") if node.attrib.get("Name") == overlay),
        None,
    )
    if file_node is None:
        raise RuntimeError(f"{xml_path} has no File Name={overlay}")

    curve_limb_nodes = [
        node for node in list(file_node)
        if node.tag == "Limb" and node.attrib.get("LimbType") == "Curve"
    ]
    resources = [
        node for node in list(file_node)
        if node.tag in {"Texture", "Array", "DList", "Mtx", "Animation", "CurveAnimation"}
        or (node.tag == "Skeleton" and node.attrib.get("Type") == "Curve")
        or (node.tag == "Limb" and node.attrib.get("LimbType") == "Curve")
    ]
    if not resources:
        raise RuntimeError(f"{xml_path} contains no supported resources for {overlay}")

    definitions = ['#include "ultra64.h"']
    if any(resource.tag == "Animation" for resource in resources):
        definitions.append('#include "animation.h"')
    if any(resource.tag in {"Skeleton", "CurveAnimation", "Limb"} for resource in resources):
        definitions.append('#include "curve.h"')
    definitions.append("")
    appended_assets: list[dict[str, object]] = []
    seen_symbols: set[str] = set()

    for resource in resources:
        name = resource.attrib.get("Name", "")
        if not name or name in seen_symbols:
            raise RuntimeError(f"Missing or duplicate resource symbol {name!r} in {xml_path}")
        seen_symbols.add(name)
        offset = int(resource.attrib["Offset"], 0)
        dynamic = False

        if resource.tag == "Texture":
            width = int(resource.attrib["Width"], 0)
            height = int(resource.attrib["Height"], 0)
            bits_match = re.search(r"(\d+)$", resource.attrib["Format"])
            if bits_match is None:
                raise RuntimeError(f"Unknown texture format {resource.attrib['Format']} for {name}")
            total_bits = width * height * int(bits_match.group(1))
            if total_bits % 8:
                raise RuntimeError(f"Unaligned texture size for {name}")
            size = total_bits // 8
            if offset % 8 == 0 and size % 8 == 0:
                c_type = "u64"
            elif offset % 4 == 0 and size % 4 == 0:
                c_type = "u32"
            else:
                raise RuntimeError(f"Texture {name} has unsupported alignment/size ({offset:#x}, {size:#x})")
            count = size // TYPE_SIZES[c_type]
            kind = "bytes"
            definitions.append(f"{c_type} {name}[{count}];")

        elif resource.tag == "Array":
            count = int(resource.attrib["Count"], 0)
            child = next(iter(list(resource)), None)
            if child is None:
                raise RuntimeError(f"Array {name} has no element descriptor")
            if child.tag == "Vtx":
                c_type, element_size, kind = "Vtx", 16, "vtx"
            elif child.tag == "Vector" and child.attrib.get("Type") == "s16" and int(child.attrib.get("Dimensions", "0")) == 3:
                c_type, element_size, kind = "Vec3s", 6, "swap16"
            elif child.tag == "Scalar":
                c_type = child.attrib.get("Type", "")
                element_size = TYPE_SIZES.get(c_type, 0)
                kind = "swap16" if element_size == 2 else "swap32" if element_size == 4 else "bytes"
            else:
                raise RuntimeError(f"Unsupported array element {child.tag} for {name}")
            if element_size <= 0 or count <= 0:
                raise RuntimeError(f"Invalid array descriptor for {name}")
            size = count * element_size
            definitions.append(f"{c_type} {name}[{count}];")

        elif resource.tag == "DList":
            c_type = "Gfx"
            size = dlist_storage_capacity(file_node, resource)
            count = size // TYPE_SIZES["Gfx"]
            kind = "dlist_static"
            definitions.append(f"Gfx {name}[{count}];")

        elif resource.tag == "Mtx":
            c_type, count, size, kind = "Mtx", 1, TYPE_SIZES["Mtx"], "swap16"
            definitions.append(f"Mtx {name};")

        elif resource.tag == "Animation":
            c_type, count, size, kind = "AnimationHeader", 1, 0x10, "animation_header"
            definitions.append(f"AnimationHeader {name};")

        elif resource.tag == "CurveAnimation":
            c_type, count, size, kind = "CurveAnimationHeader", 1, 0x10, "curve_animation"
            definitions.append(f"CurveAnimationHeader {name};")

        elif resource.tag == "Skeleton" and resource.attrib.get("Type") == "Curve":
            c_type, count, size, kind = "CurveSkeletonHeader", 1, 0x8, "curve_skeleton"
            definitions.append(f"CurveSkeletonHeader {name};")
            definitions.append(
                f"static SkelCurveLimb* {name}_WebLimbPointers[{max(1, len(curve_limb_nodes))}];"
            )

        elif resource.tag == "Limb" and resource.attrib.get("LimbType") == "Curve":
            c_type, count, size, kind = "SkelCurveLimb", 1, 0xC, "curve_limb"
            definitions.append(f"SkelCurveLimb {name};")

        else:
            raise RuntimeError(f"Unsupported full-overlay resource {resource.tag} for {name}")

        appended_assets.append({
            "symbol": name,
            "offset": offset,
            "size": size,
            "kind": kind,
            "count": count,
            "dynamic": dynamic,
            "collision_name": "",
            "collision_offset": 0,
            "field_offset": 0,
        })

    stub_path = output / "asset_stubs" / include_path
    stub_path.parent.mkdir(parents=True, exist_ok=True)
    stub_path.write_text("\n".join(definitions) + "\n", encoding="utf-8")
    return appended_assets


def function_name(source_path: str) -> str:
    return "WebAssets_Load_" + re.sub(r"[^A-Za-z0-9_]", "_", source_path)


def prepare(root: Path, output: Path, version: str) -> list[str]:
    segment_csv = root / "baseroms" / version / "segments.csv"
    segments = load_segment_info(segment_csv)
    version_config_path = root / "baseroms" / version / "config.yml"
    version_config_data = yaml.safe_load(version_config_path.read_text(encoding="utf-8"))

    # The original message lookup tables live inside the ROM-backed code
    # segment. Generate their locations from this version's own config and
    # segment order so the browser adapter does not hardcode a different ROM.
    code_index, code_vram = segments["code"]
    message_tables = {
        "NES": ("nes_message_data_static", "sNesMessageEntryTable"),
        "GER": ("ger_message_data_static", "sGerMessageEntryTable"),
        "FRA": ("fra_message_data_static", "sFraMessageEntryTable"),
        "STAFF": ("staff_message_data_static", "sStaffMessageEntryTable"),
    }
    variables = version_config_data.get("variables", {})
    config_lines = [
        "#ifndef WEB_MESSAGE_CONFIG_H",
        "#define WEB_MESSAGE_CONFIG_H",
        "",
        f"#define WEB_MESSAGE_CODE_DMA_INDEX {code_index}U",
    ]
    for language, (segment_name, table_symbol) in message_tables.items():
        if segment_name not in segments:
            raise RuntimeError(f"{segment_name} is missing from {segment_csv}")
        if table_symbol not in variables:
            raise RuntimeError(f"{table_symbol} is missing from {version_config_path}")
        segment_index, _ = segments[segment_name]
        table_address = int(variables[table_symbol])
        table_offset = table_address - code_vram
        if table_offset < 0:
            raise RuntimeError(f"{table_symbol} is below the code segment VRAM base")
        config_lines.extend([
            f"#define WEB_MESSAGE_{language}_DMA_INDEX {segment_index}U",
            f"#define WEB_MESSAGE_{language}_TABLE_OFFSET 0x{table_offset:X}U",
        ])
    config_lines += ["", "#endif", ""]
    generated_headers = output / "generated_headers"
    generated_headers.mkdir(parents=True, exist_ok=True)
    (generated_headers / "web_message_config.h").write_text(
        "\n".join(config_lines), encoding="utf-8"
    )
    asset_start_offsets = {
        item["name"]: int(item.get("start_offset") or 0)
        for item in version_config_data.get("assets", [])
    }
    stub_root = output / "asset_stubs"
    source_root = output / "generated_sources"
    overlay_sources = sorted((root / "src/overlays").rglob("*.c"))
    code_sources = sorted((root / "src/code").glob("*.c"))
    source_paths = overlay_sources + code_sources
    macros = load_preprocessor_macros(root, version)
    loaders: list[tuple[str, int, list[dict[str, object]]]] = []
    prepared_sources: list[str] = []

    for source_path in source_paths:
        source_rel = source_path.relative_to(root).as_posix()
        if source_rel.endswith(".inc.c"):
            continue
        source_text = source_path.read_text(encoding="utf-8")
        # Most code files have no ROM-backed asset includes. Avoid running
        # the conditional scanner on unrelated source, which may contain
        # preprocessor examples in comments or other non-include constructs.
        if not INCLUDE_RE.search(source_text):
            continue
        try:
            active_starts = active_include_line_starts(source_text, macros)
        except RuntimeError as exc:
            raise RuntimeError(f"{source_rel}: {exc}") from exc
        include_matches = [
            match
            for match in INCLUDE_RE.finditer(source_text)
            if source_text.rfind("\n", 0, match.start()) + 1 in active_starts
        ]
        if not include_matches:
            continue

        appended_assets: list[dict[str, object]] = []
        declaration_replacements: list[tuple[int, int, str]] = []
        asset_kind = include_matches[0].group("asset_kind")
        asset_bucket = include_matches[0].group("overlay")
        descriptor_name = asset_bucket if asset_kind == "overlays" else "code"
        asset_config_name = f"{asset_kind}/{asset_bucket}"
        asset_base_offset = asset_start_offsets.get(asset_config_name, 0)
        if asset_kind == "code" and asset_config_name not in asset_start_offsets:
            raise RuntimeError(
                f"{asset_config_name} has no start_offset in {version_config_path}"
            )
        xml_path = root / "assets" / "xml" / asset_kind / f"{asset_bucket}.xml"
        xml_document = ET.parse(xml_path).getroot()
        file_node = next(
            (node for node in xml_document.iter("File") if node.attrib.get("Name") == descriptor_name),
            None,
        )
        if file_node is None:
            raise RuntimeError(f"{xml_path} has no File Name={descriptor_name}")
        collision_nodes = (
            [node for node in list(file_node) if node.tag == "Collision"]
            if asset_kind == "overlays"
            else []
        )

        for include_match in include_matches:
            dynamic = False
            overlay = include_match.group("overlay")
            include_path = include_match.group("path")
            include_file = include_match.group("file") + include_match.group("suffix")
            if include_match.group("suffix") == ".c" and asset_kind == "overlays":
                appended_assets.extend(
                    build_full_overlay_asset_stub(output, include_path, xml_path, descriptor_name)
                )
                # Inline the generated declarations into the temporary copy of
                # the original source. This avoids relying on quoted-include
                # search order for an asset file that only exists in the build
                # directory, while leaving the checked-in game source untouched.
                stub_path = stub_root / include_path
                stub_lines = stub_path.read_text(encoding="utf-8").splitlines()
                declarations = [
                    line for line in stub_lines
                    if line.strip() != '#include "ultra64.h"'
                ]
                declaration_replacements.append(
                    (include_match.start(), include_match.end(), "\n".join(declarations))
                )
                print(f"Inlined generated overlay declarations: {source_rel} -> {include_path}")
                continue

            resource_name = include_file.removesuffix(".inc.c").split(".", 1)[0]
            resource = find_resource(xml_path, descriptor_name, resource_name)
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
                dynamic = declared_count == ""
                if dynamic:
                    declaration_text = source_text[declaration.start():declaration.end()]
                    storage = "static " if declaration_text.lstrip().startswith("static ") else ""
                    pointer_declaration = f"{storage}{c_type}* {symbol};"
                    include_end = source_text.find("};", include_match.end())
                    if include_end < 0:
                        raise RuntimeError(f"Cannot find closing brace for {include_path} in {source_rel}")
                    declaration_replacements.append(
                        (declaration.start(), include_end + 2, pointer_declaration)
                    )
                    count = 0
                    size = 0
                else:
                    try:
                        count = int(declared_count, 0)
                    except ValueError as exc:
                        raise RuntimeError(
                            f"Collision child {resource_name} needs a fixed C array length in {source_rel}"
                        ) from exc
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
                dlist_capacity = (
                    dlist_storage_capacity(file_node, resource)
                    if resource.tag == "DList" and not declared_count.isdigit()
                    else None
                )
                size, count, kind = resource_size(
                    resource, c_type, declared_count, dlist_capacity
                )
                if kind == "dlist_dynamic":
                    dynamic = True
                    declaration_text = source_text[declaration.start():declaration.end()]
                    storage = "static " if declaration_text.lstrip().startswith("static ") else ""
                    pointer_declaration = f"{storage}{c_type}* {symbol};"
                    include_end = source_text.find("};", include_match.end())
                    if include_end < 0:
                        raise RuntimeError(f"Cannot find closing brace for {include_path} in {source_rel}")
                    declaration_replacements.append(
                        (declaration.start(), include_end + 2, pointer_declaration)
                    )
                # XML offsets are relative to the asset collection. Code
                # collections occupy a subrange of the single ROM "code"
                # segment, so add the configured base offset before DMA.
                offset = int(resource.attrib["Offset"], 0) + asset_base_offset
                collision_name = ""
                collision_offset = 0
                field_offset = 0

            if not dynamic:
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
                    "offset": offset if kind not in COLLISION_CHILD_KINDS else 0,
                    "size": size,
                    "kind": kind,
                    "count": count,
                    "dynamic": dynamic,
                    "collision_name": collision_name,
                    "collision_offset": collision_offset,
                    "field_offset": field_offset,
                }
            )

        overlay = include_matches[0].group("overlay")
        if any(
            match.group("overlay") != overlay or match.group("asset_kind") != asset_kind
            for match in include_matches
        ):
            raise RuntimeError(f"One C source references more than one asset segment: {source_rel}")
        segment_name = overlay if asset_kind == "overlays" else "code"
        if segment_name not in segments:
            raise RuntimeError(f"{segment_name} is missing from {segment_csv}")
        index, overlay_vram_start = segments[segment_name]
        if overlay_vram_start == 0:
            raise RuntimeError(f"{segment_name} has no VRAM start in {segment_csv}")
        function = function_name(source_rel)

        loader_lines = [
            "",
            "/* Generated ROM-backed initializer for this original overlay source. */",
            "#include <stddef.h>",
            "#include <stdlib.h>",
            "#include <string.h>",
            "extern void* malloc(size_t size);",
            "extern void free(void* pointer);",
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
            if str(item["kind"]) not in COLLISION_CHILD_KINDS
            and str(item["kind"]) != "collision_header"
            and str(item["kind"]) != "dlist_static"
        ) if any(
            str(item["kind"]) not in COLLISION_CHILD_KINDS
            and str(item["kind"]) != "collision_header"
            and str(item["kind"]) != "dlist_static"
            for item in appended_assets
        ) else 0
        if required_end:
            loader_lines.append(f"    if (overlaySize < 0x{required_end:X}U) return -2;")

        # Copy ordinary overlay assets at their XML-declared offsets.
        for item in appended_assets:
            kind = str(item["kind"])
            if kind in COLLISION_CHILD_KINDS or kind == "collision_header":
                continue
            symbol = str(item["symbol"])
            offset = int(item["offset"])
            size = int(item["size"])
            if kind == "curve_animation":
                loader_lines += [
                    "    {",
                    f"        if (overlaySize < 0x{offset + 0x10:X}U) return -24;",
                    f"        u32 knotAddress = WebOverlay_ReadBE32(overlayData + 0x{offset:X}U);",
                    f"        u32 interpolationAddress = WebOverlay_ReadBE32(overlayData + 0x{offset + 4:X}U);",
                    f"        u32 constantAddress = WebOverlay_ReadBE32(overlayData + 0x{offset + 8:X}U);",
                    f"        if (knotAddress < 0x{overlay_vram_start:X}U || interpolationAddress < 0x{overlay_vram_start:X}U || constantAddress < 0x{overlay_vram_start:X}U) return -25;",
                    f"        size_t knotOffset = (size_t)(knotAddress - 0x{overlay_vram_start:X}U);",
                    f"        size_t interpolationOffset = (size_t)(interpolationAddress - 0x{overlay_vram_start:X}U);",
                    f"        size_t constantOffset = (size_t)(constantAddress - 0x{overlay_vram_start:X}U);",
                    f"        if (knotOffset >= constantOffset || constantOffset >= interpolationOffset || interpolationOffset >= 0x{offset:X}U) return -26;",
                    "        size_t knotBytes = constantOffset - knotOffset;",
                    "        size_t constantBytes = interpolationOffset - constantOffset;",
                    f"        size_t interpolationBytes = 0x{offset:X}U - interpolationOffset;",
                    "        if (knotBytes == 0U || constantBytes == 0U || interpolationBytes == 0U || (constantBytes % 2U) != 0U || (interpolationBytes % sizeof(CurveInterpKnot)) != 0U) return -27;",
                    "        if (knotOffset > overlaySize || knotBytes > overlaySize - knotOffset || constantOffset > overlaySize || constantBytes > overlaySize - constantOffset || interpolationOffset > overlaySize || interpolationBytes > overlaySize - interpolationOffset) return -28;",
                    "        u8* knotCounts = (u8*)malloc(knotBytes);",
                    "        s16* constantData = (s16*)malloc(constantBytes);",
                    "        CurveInterpKnot* interpolationData = (CurveInterpKnot*)malloc(interpolationBytes);",
                    "        if (knotCounts == NULL || constantData == NULL || interpolationData == NULL) { free(knotCounts); free(constantData); free(interpolationData); return -29; }",
                    "        memcpy(knotCounts, overlayData + knotOffset, knotBytes);",
                    "        memcpy(constantData, overlayData + constantOffset, constantBytes);",
                    "        WebOverlay_Swap16(constantData, constantBytes);",
                    "        size_t interpolationCount = interpolationBytes / sizeof(CurveInterpKnot);",
                    "        for (size_t i = 0U; i < interpolationCount; i++) {",
                    "            const u8* source = overlayData + interpolationOffset + i * sizeof(CurveInterpKnot);",
                    "            interpolationData[i].flags = WebOverlay_ReadBE16(source);",
                    "            interpolationData[i].abscissa = (s16)WebOverlay_ReadBE16(source + 2U);",
                    "            interpolationData[i].leftGradient = (s16)WebOverlay_ReadBE16(source + 4U);",
                    "            interpolationData[i].rightGradient = (s16)WebOverlay_ReadBE16(source + 6U);",
                    "            u32 ordinateBits = WebOverlay_ReadBE32(source + 8U);",
                    "            memcpy(&interpolationData[i].ordinate, &ordinateBits, sizeof(ordinateBits));",
                    "        }",
                    f"        {symbol}.knotCounts = knotCounts;",
                    f"        {symbol}.interpolationData = interpolationData;",
                    f"        {symbol}.constantData = constantData;",
                    f"        {symbol}.unk_0C = (s16)WebOverlay_ReadBE16(overlayData + 0x{offset + 12:X}U);",
                    f"        {symbol}.frameCount = (s16)WebOverlay_ReadBE16(overlayData + 0x{offset + 14:X}U);",
                    "    }",
                ]
                continue
            if kind == "curve_skeleton":
                limb_items = [
                    candidate for candidate in appended_assets
                    if str(candidate["kind"]) == "curve_limb"
                ]
                pointer_array = f"{symbol}_WebLimbPointers"
                loader_lines += [
                    "    {",
                    f"        u32 limbArrayAddress = WebOverlay_ReadBE32(overlayData + 0x{offset:X}U);",
                    f"        u32 limbCount = overlayData[0x{offset + 4:X}U];",
                    f"        if (limbCount == 0U || limbCount > {len(limb_items)}U) return -30;",
                    f"        if (limbArrayAddress < 0x{overlay_vram_start:X}U) return -31;",
                    f"        size_t limbArrayOffset = (size_t)(limbArrayAddress - 0x{overlay_vram_start:X}U);",
                    "        if ((limbArrayOffset & 3U) != 0U || limbArrayOffset > overlaySize || limbCount > (overlaySize - limbArrayOffset) / 4U) return -32;",
                    "        for (size_t i = 0U; i < limbCount; i++) {",
                    "            u32 limbAddress = WebOverlay_ReadBE32(overlayData + limbArrayOffset + i * 4U);",
                    "            s32 foundLimb = 0;",
                    *[
                        f"            if (limbAddress == 0x{overlay_vram_start + int(candidate['offset']):X}U) {{ {pointer_array}[i] = &{candidate['symbol']}; foundLimb = 1; }}"
                        for candidate in limb_items
                    ],
                    "            if (!foundLimb) return -33;",
                    "        }",
                    f"        {symbol}.limbs = {pointer_array};",
                    f"        {symbol}.limbCount = (u8)limbCount;",
                    "    }",
                ]
                continue
            if kind == "curve_limb":
                dlist_items = [
                    candidate for candidate in appended_assets
                    if str(candidate["kind"]) in {"dlist_static", "dlist_dynamic"}
                ]
                loader_lines += [
                    "    {",
                    f"        if (overlaySize < 0x{offset + 0xC:X}U) return -34;",
                    f"        {symbol}.child = overlayData[0x{offset:X}U];",
                    f"        {symbol}.sibling = overlayData[0x{offset + 1:X}U];",
                ]
                for slot in range(2):
                    address_name = f"dListAddress{slot}"
                    loader_lines.append(
                        f"        u32 {address_name} = WebOverlay_ReadBE32(overlayData + 0x{offset + 4 + slot * 4:X}U);"
                    )
                    loader_lines.append(f"        if ({address_name} == 0U) {{ {symbol}.dList[{slot}] = NULL; }}")
                    for candidate in dlist_items:
                        loader_lines.append(
                            f"        else if ({address_name} == 0x{overlay_vram_start + int(candidate['offset']):X}U) {{ {symbol}.dList[{slot}] = {candidate['symbol']}; }}"
                        )
                    loader_lines.append(f"        else return -{35 + slot};")
                loader_lines += ["    }"]
                continue
            if kind == "animation_header":
                loader_lines += [
                    "    {",
                    f"        if (overlaySize < 0x{offset + 0x10:X}U) return -18;",
                    f"        u32 frameAddress = WebOverlay_ReadBE32(overlayData + 0x{offset + 4:X}U);",
                    f"        u32 jointAddress = WebOverlay_ReadBE32(overlayData + 0x{offset + 8:X}U);",
                    f"        if (frameAddress < 0x{overlay_vram_start:X}U || jointAddress < 0x{overlay_vram_start:X}U) return -19;",
                    f"        size_t frameOffset = (size_t)(frameAddress - 0x{overlay_vram_start:X}U);",
                    f"        size_t jointOffset = (size_t)(jointAddress - 0x{overlay_vram_start:X}U);",
                    f"        if (frameOffset >= jointOffset || jointOffset >= 0x{offset:X}U) return -20;",
                    "        size_t frameBytes = jointOffset - frameOffset;",
                    f"        size_t jointBytes = 0x{offset:X}U - jointOffset;",
                    "        if (frameBytes == 0U || jointBytes == 0U || (frameBytes % 2U) != 0U || (jointBytes % 6U) != 0U) return -21;",
                    "        if (frameOffset > overlaySize || frameBytes > overlaySize - frameOffset || jointOffset > overlaySize || jointBytes > overlaySize - jointOffset) return -22;",
                    "        s16* frameData = (s16*)malloc(frameBytes);",
                    "        JointIndex* jointIndices = (JointIndex*)malloc(jointBytes);",
                    "        if (frameData == NULL || jointIndices == NULL) { free(frameData); free(jointIndices); return -23; }",
                    "        memcpy(frameData, overlayData + frameOffset, frameBytes);",
                    "        memcpy(jointIndices, overlayData + jointOffset, jointBytes);",
                    "        WebOverlay_Swap16(frameData, frameBytes);",
                    "        WebOverlay_Swap16(jointIndices, jointBytes);",
                    f"        {symbol}.common.frameCount = (s16)WebOverlay_ReadBE16(overlayData + 0x{offset:X}U);",
                    f"        {symbol}.frameData = frameData;",
                    f"        {symbol}.jointIndices = jointIndices;",
                    f"        {symbol}.staticIndexMax = WebOverlay_ReadBE16(overlayData + 0x{offset + 12:X}U);",
                    "    }",
                ]
                continue
            if kind in {"dlist_dynamic", "dlist_static"}:
                loader_lines += [
                    "    {",
                    "        size_t commandCount = 0U; s32 foundEnd = 0;",
                    f"        if (overlaySize < 0x{offset:X}U) return -13;",
                    *(
                        [f"        size_t commandCapacity = (sizeof({symbol}) / sizeof({symbol}[0]));"]
                        if kind == "dlist_static"
                        else [f"        size_t commandCapacity = (overlaySize - 0x{offset:X}U) / 8U;"]
                    ),
                    f"        size_t availableCommands = (overlaySize - 0x{offset:X}U) / 8U;",
                    "        if (commandCapacity > availableCommands) commandCapacity = availableCommands;",
                    "        while (commandCount < commandCapacity) {",
                    f"            const u8* command = overlayData + 0x{offset:X}U + commandCount * 8U;",
                    "            commandCount++;",
                    "            if (command[0] == 0xDFU) { foundEnd = 1; break; }",
                    "        }",
                    "        if (!foundEnd || commandCount == 0U) return -14;",
                    "        size_t bytes = commandCount * 8U;",
                    *(
                        [f"        if (bytes > sizeof({symbol})) return -15;"]
                        if kind == "dlist_static"
                        else [f"        {symbol} = (Gfx*)malloc(bytes); if ({symbol} == NULL) return -15;"]
                    ),
                    f"        memcpy({symbol}, overlayData + 0x{offset:X}U, bytes);",
                    f"        WebOverlay_Swap32({symbol}, bytes);",
                    "    }",
                ]
                continue
            loader_lines += [
                f"    if (sizeof({symbol}) != 0x{size:X}U || overlaySize < 0x{offset + size:X}U) return -11;",
                f"    memcpy({symbol}, overlayData + 0x{offset:X}U, 0x{size:X}U);",
            ]
            if kind == "swap16":
                loader_lines.append(f"    WebOverlay_Swap16({symbol}, sizeof({symbol}));")
            elif kind == "swap32":
                loader_lines.append(f"    WebOverlay_Swap32({symbol}, sizeof({symbol}));")
            elif kind == "vtx":
                loader_lines.append(f"    WebOverlay_SwapVtx({symbol}, sizeof({symbol}));")

        collision_headers = {
            str(item["symbol"]): item
            for item in appended_assets
            if str(item["kind"]) == "collision_header"
        }
        children_by_collision: dict[str, dict[str, dict[str, object]]] = {}
        for item in appended_assets:
            kind = str(item["kind"])
            if kind in COLLISION_CHILD_KINDS:
                children_by_collision.setdefault(str(item["collision_name"]), {})[kind] = item

        collision_names = sorted(set(collision_headers) | set(children_by_collision))
        for collision_name in collision_names:
            header_item = collision_headers.get(collision_name)
            if header_item is None:
                raise RuntimeError(
                    f"Collision children for {collision_name} in {source_rel} have no CollisionHeader include"
                )

            header_symbol = str(header_item["symbol"])
            header_offset = int(header_item["offset"])
            children = children_by_collision.get(collision_name, {})
            surface_count_var = f"web_{header_symbol}_surface_count"
            loader_lines.append(f"    size_t {surface_count_var} = 0U;")
            loader_lines += [
                f"    if (sizeof({header_symbol}) != 0x2CU || overlaySize < 0x{header_offset + 0x2C:X}U) return -12;",
                f"    memcpy(&{header_symbol}, overlayData + 0x{header_offset:X}U, 0x2CU);",
                f"    WebOverlay_Swap16(&{header_symbol}, 0x10U);",
                f"    WebOverlay_Swap16((u8*)&{header_symbol} + 0x14U, 2U);",
                f"    WebOverlay_Swap16((u8*)&{header_symbol} + 0x24U, 2U);",
                f"    {header_symbol}.vtxList = NULL;",
                f"    {header_symbol}.polyList = NULL;",
                f"    {header_symbol}.surfaceTypeList = NULL;",
                f"    {header_symbol}.bgCamList = NULL;",
                f"    {header_symbol}.waterBoxes = NULL;",
            ]

            def emit_collision_array(
                child_kind: str,
                field_name: str,
                pointer_offset: int,
                c_type: str,
                element_size: int,
                count_lines: list[str],
                swap_kind: str,
                error_id: int,
                count_result_var: str | None = None,
            ) -> None:
                item = children.get(child_kind)
                address_expr = (
                    f"WebOverlay_ReadBE32(overlayData + 0x{header_offset + pointer_offset:X}U)"
                )
                loader_lines.extend([
                    "    {",
                    f"        u32 address = {address_expr};",
                    "        size_t count = 0U;",
                ])
                loader_lines.extend(f"        {line}" for line in count_lines)
                loader_lines.extend([
                    "        size_t bytes = count * " + f"{element_size}U;",
                    "        size_t dataOffset = 0U;",
                    "        if (count == 0U) {",
                    f"            {header_symbol}.{field_name} = NULL;",
                    "        } else {",
                    f"            if (address == 0U || address < 0x{overlay_vram_start:X}U) return -{error_id};",
                    f"            dataOffset = (size_t)(address - 0x{overlay_vram_start:X}U);",
                    f"            if (dataOffset > overlaySize || bytes > overlaySize - dataOffset) return -{error_id + 1};",
                ])
                if item is None:
                    loader_lines.extend([
                        f"            return -{error_id + 2};",
                    ])
                else:
                    symbol = str(item["symbol"])
                    if bool(item.get("dynamic", False)):
                        loader_lines.append(
                            f"            {symbol} = ({c_type}*)malloc(bytes); if ({symbol} == NULL) return -{error_id + 2};"
                        )
                    else:
                        loader_lines.append(
                            f"            if (bytes > sizeof({symbol})) return -{error_id + 2};"
                        )
                    loader_lines.append(
                        f"            memcpy({symbol}, overlayData + dataOffset, bytes);"
                    )
                    if swap_kind == "swap16":
                        loader_lines.append(f"            WebOverlay_Swap16({symbol}, bytes);")
                    elif swap_kind == "swap32":
                        loader_lines.append(f"            WebOverlay_Swap32({symbol}, bytes);")
                    elif swap_kind == "water":
                        loader_lines.extend([
                            f"            for (size_t i = 0; i < count; i++) {{",
                            f"                WebOverlay_Swap16((u8*)&{symbol}[i], 10U);",
                            f"                WebOverlay_Swap32((u8*)&{symbol}[i] + 12U, 4U);",
                            "            }",
                        ])
                    loader_lines.append(
                        f"            {header_symbol}.{field_name} = ({c_type}*){symbol};"
                    )
                    if count_result_var:
                        loader_lines.append(f"            {count_result_var} = count;")
                loader_lines.extend([
                    "        }",
                    "    }",
                ])

            # Load vertices and polygons first: surface and camera table lengths
            # are derived from the actual indices stored in these ROM structures.
            emit_collision_array(
                "collision_vtx", "vtxList", 0x10, "Vec3s", 6,
                [f"count = {header_symbol}.numVertices;"], "swap16", 20
            )
            poly_item = children.get("collision_poly")
            poly_symbol = str(poly_item["symbol"]) if poly_item is not None else "NULL"
            emit_collision_array(
                "collision_poly", "polyList", 0x18, "CollisionPoly", 0x10,
                [f"count = {header_symbol}.numPolygons;"], "swap16", 24
            )

            # SurfaceType entries are addressed by CollisionPoly.type, so their
            # exact count is one greater than the largest referenced type index.
            surface_count_lines = [
                "count = 0U;",
            ]
            if poly_item is not None:
                surface_count_lines.extend([
                    f"for (size_t i = 0; i < {header_symbol}.numPolygons; i++) {{",
                    f"    size_t typeIndex = (size_t){poly_symbol}[i].type;",
                    "    if (typeIndex + 1U > count) count = typeIndex + 1U;",
                    "}",
                ])
            emit_collision_array(
                "collision_surface", "surfaceTypeList", 0x1C, "SurfaceType", 8,
                surface_count_lines, "swap32", 28, surface_count_var
            )

            water_item = children.get("collision_water")
            water_symbol = str(water_item["symbol"]) if water_item is not None else "NULL"
            emit_collision_array(
                "collision_water", "waterBoxes", 0x28, "WaterBox", 0x10,
                [f"count = {header_symbol}.numWaterBoxes;"], "water", 32
            )

            # The camera index is an unsigned 8-bit field in both SurfaceType
            # and WaterBox data. The ROM itself determines the table length.
            bgcam_item = children.get("collision_bgcam")
            if bgcam_item is None:
                loader_lines.extend([
                    "    {",
                    f"        u32 address = WebOverlay_ReadBE32(overlayData + 0x{header_offset + 0x20:X}U);",
                    f"        if (address != 0U && ({surface_count_var} != 0U || {header_symbol}.numWaterBoxes != 0U)) return -36;",
                    f"        {header_symbol}.bgCamList = NULL;",
                    "    }",
                ])
            else:
                bgcam_symbol = str(bgcam_item["symbol"])
                bgcam_dynamic = bool(bgcam_item.get("dynamic", False))
                loader_lines.extend([
                    "    {",
                    f"        u32 address = WebOverlay_ReadBE32(overlayData + 0x{header_offset + 0x20:X}U);",
                    "        size_t count = 0U;",
                    *((
                        f"        for (size_t i = 0; i < {surface_count_var}; i++) {{",
                        f"            size_t index = (size_t)({str(children['collision_surface']['symbol'])}[i].data[0] & 0xFFU);",
                        "            if (index + 1U > count) count = index + 1U;",
                        "        }",
                    ) if "collision_surface" in children else ("        /* No surface table was supplied by this overlay. */",)),
                    *((
                        f"        for (size_t i = 0; i < {header_symbol}.numWaterBoxes; i++) {{",
                        f"            size_t index = (size_t)({water_symbol}[i].properties & 0xFFU);",
                        "            if (index + 1U > count) count = index + 1U;",
                        "        }",
                    ) if water_item is not None else ("        /* No water-box table was supplied by this overlay. */",)),
                    f"        if (count > {MAX_BG_CAM_INFOS}U) return -37;",
                    "        if (address == 0U || count == 0U) {",
                    f"            {header_symbol}.bgCamList = NULL;",
                    "        } else {",
                    f"            if (address < 0x{overlay_vram_start:X}U) return -38;",
                    f"            size_t dataOffset = (size_t)(address - 0x{overlay_vram_start:X}U);",
                    "            size_t bytes = count * 8U;",
                    "            if (dataOffset > overlaySize || bytes > overlaySize - dataOffset) return -39;",
                ])
                if bgcam_dynamic:
                    loader_lines.append(
                        f"            {bgcam_symbol} = (BgCamInfo*)malloc(bytes); if ({bgcam_symbol} == NULL) return -40;"
                    )
                else:
                    loader_lines.append(
                        f"            if (bytes > sizeof({bgcam_symbol})) return -40;"
                    )
                loader_lines.extend([
                    f"            for (size_t i = 0; i < count; i++) {{",
                    "                const u8* raw = overlayData + dataOffset + i * 8U;",
                    "                u16 setting = WebOverlay_ReadBE16(raw);",
                    "                s16 dataCount = (s16)WebOverlay_ReadBE16(raw + 2U);",
                    "                u32 dataAddress = WebOverlay_ReadBE32(raw + 4U);",
                    f"                {bgcam_symbol}[i].setting = setting;",
                    f"                {bgcam_symbol}[i].count = dataCount;",
                    "                if (dataAddress == 0U) {",
                    f"                    {bgcam_symbol}[i].bgCamFuncData = NULL;",
                    "                } else {",
                    "                    size_t dataSize;",
                    "                    size_t cameraOffset;",
                    "                    void* cameraData;",
                    "                    if (setting == 0x1EU) {",
                    "                        if (dataCount <= 0) return -41;",
                    "                        dataSize = (size_t)dataCount * 6U;",
                    "                    } else {",
                    "                        dataSize = 0x12U;",
                    "                    }",
                    f"                    if (dataAddress < 0x{overlay_vram_start:X}U) return -42;",
                    f"                    cameraOffset = (size_t)(dataAddress - 0x{overlay_vram_start:X}U);",
                    "                    if (cameraOffset > overlaySize || dataSize > overlaySize - cameraOffset) return -43;",
                    "                    cameraData = malloc(dataSize); if (cameraData == NULL) return -44;",
                    "                    memcpy(cameraData, overlayData + cameraOffset, dataSize);",
                    "                    WebOverlay_Swap16(cameraData, dataSize);",
                    f"                    {bgcam_symbol}[i].bgCamFuncData = (Vec3s*)cameraData;",
                    "                }",
                    "            }",
                    f"            {header_symbol}.bgCamList = (BgCamInfo*){bgcam_symbol};",
                    "        }",
                    "    }",
                ])

        loader_lines += [
            "    return 0;",
            "}",
            "",
        ]

        # Apply declaration changes from right to left so source offsets remain valid.
        for start, end, replacement_text in sorted(declaration_replacements, reverse=True):
            source_text = source_text[:start] + replacement_text + source_text[end:]

        generated_source = source_root / source_rel
        generated_source.parent.mkdir(parents=True, exist_ok=True)
        generated_source.write_text("#include <stdlib.h>\n" + source_text + "\n" + "\n".join(loader_lines), encoding="utf-8")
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
            (
                int(item["offset"]) + int(item["size"])
                for _, assets in entries
                for item in assets
                if str(item["kind"]) != "dlist_static"
            ),
            default=0,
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