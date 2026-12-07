#!/usr/bin/env python3
"""Generate declaration-only asset headers from the repository's XML descriptors.

This does not read, extract, embed, or distribute ROM data. It writes only C
extern declarations into the CI build directory, never into the tracked tree.
"""
from __future__ import annotations

import argparse
import re
from pathlib import Path
import sys
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]

def get_existing_enum_names() -> set[str]:
    """Return enum tags already declared by the original project headers."""
    enum_names: set[str] = set()
    for header_path in (ROOT / "include").rglob("*.h"):
        try:
            source = header_path.read_text(encoding="utf-8")
        except (OSError, UnicodeError):
            continue
        enum_names.update(re.findall(r"typedef\s+enum\s+(\w+)\s*\{", source))
    return enum_names


sys.path.insert(0, str(ROOT))

from tools import version_config  # noqa: E402
from tools.assets.descriptor.base import (  # noqa: E402
    BaseromFileBackingMemory,
    get_resources_desc,
)
from tools.assets.extract import z64_resource_handlers  # noqa: E402
from tools.assets.extract.extase import File  # noqa: E402
from tools.assets.extract.z64_resource_handlers import (  # noqa: E402
    ResourceNeedsPostProcessWithPoolResourcesException,
)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", default="gc-eu-mq")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument(
        "--only",
        nargs="*",
        default=[],
        help="Emit headers for exact paths below assets/",
    )
    parser.add_argument(
        "--prefix",
        nargs="*",
        default=[],
        help="Emit headers for all asset paths below these prefixes, e.g. objects",
    )
    args = parser.parse_args()

    # Declaration-only mode: XML descriptors provide the declarations, but
    # exact display-list lengths are discovered by parsing ROM bytes. Unsized
    # extern arrays avoid guessing lengths or inventing resource contents.
    from tools.assets.extract.extase_oot64 import dlist_resources

    dlist_resources.EXPLICIT_DL_AND_TEX_SIZES = False
    z64_resource_handlers.register_resource_handlers()

    vc = version_config.load_version_config(args.version)
    pools = get_resources_desc(vc)
    only = {Path(item) for item in args.only}
    prefixes = {Path(item) for item in args.prefix}
    output_root = args.output.resolve()
    output_root.mkdir(parents=True, exist_ok=True)
    emitted = 0
    existing_enum_names = get_existing_enum_names()

    for pool in pools:
        selected = [
            coll
            for coll in pool.collections
            if (
                (not only and not prefixes)
                or coll.out_path in only
                or any(prefix == coll.out_path or prefix in coll.out_path.parents for prefix in prefixes)
            )
        ]
        if not selected:
            continue

        files_by_collection = {}
        resources_by_desc = {}
        pending_callbacks = []

        # Instantiate descriptors for the whole related XML pool so texture
        # and TLUT references can resolve, but never ask resources to parse
        # file.data (which is deliberately absent).
        for collection in pool.collections:
            if not isinstance(collection.backing_memory, BaseromFileBackingMemory):
                continue
            # Resource constructors validate offsets against File.size.
            # Use a virtual address range based only on XML offsets; no bytes are
            # allocated, read, or synthesized in declaration-only mode.
            largest_offset = max((desc.offset for desc in collection.resources), default=0)
            virtual_size = largest_offset + 0x1000000
            file = File(collection.backing_memory.name, size=virtual_size, alignment=8)
            files_by_collection[collection] = file
            for desc in collection.resources:
                try:
                    resource = z64_resource_handlers.get_resource_from_desc(file, desc)
                except ResourceNeedsPostProcessWithPoolResourcesException as exc:
                    resource = exc.resource
                    pending_callbacks.append(exc)
                file.add_resource(resource)
                resources_by_desc[desc] = resource

        for exc in pending_callbacks:
            exc.callback(resources_by_desc)

        for collection in selected:
            file = files_by_collection.get(collection)
            if file is None:
                continue
            rel_dir = Path("assets") / collection.out_path
            header_path = output_root / rel_dir / f"{file.name}.h"
            header_path.parent.mkdir(parents=True, exist_ok=True)

            # Preserve the repository's original asset header when it
            # exists. These headers can contain hand-maintained size aliases
            # and version-specific declarations that are not represented in
            # the XML descriptor (for example PAUSE_MENU_CURSOR_CORNER_TEX_SIZE).
            source_header = ROOT / rel_dir / f"{file.name}.h"
            if header_path.exists():
                continue
            if source_header.is_file():
                header_path.write_text(
                    source_header.read_text(encoding="utf-8"),
                    encoding="utf-8",
                    newline="\n",
                )
                print(f"Preserved original asset header: {source_header.relative_to(ROOT)}")
                continue

            guard = (file.name + "_H").upper()
            includes = set()
            for resource in file._resources:
                includes.update(resource.get_h_includes())

            with header_path.open("w", encoding="utf-8", newline="\n") as header:
                header.write(f"#ifndef {guard}\n#define {guard}\n\n")
                for include in sorted(includes):
                    header.write(f'#include "{include}"\n')
                header.write("\n")
                for resource in file._resources:
                    try:
                        # Reuse original enum definitions such as PlayerLimb
                        # from include/*.h; never redeclare them from an asset.
                        if (
                            hasattr(resource, "enum_name")
                            and resource.enum_name in existing_enum_names
                        ):
                            header.write(
                                f"extern {resource.get_c_declaration_base()};\n"
                            )
                            continue
                        resource.write_c_declaration(header)
                    except AssertionError as exc:
                        # Declaration-only mode has no ROM bytes, so a skeleton's
                        # segmented limb-pointer array cannot be decoded. The XML
                        # still records the named Limb resources; use their
                        # declared file-offset order solely for the enum needed
                        # to compile original actor C. Runtime limb data continues
                        # to come from the user's ROM through DmaMgr.
                        if not (
                            hasattr(resource, "limbs_array_resource")
                            and hasattr(resource, "enum_member_name_none")
                            and hasattr(resource, "enum_member_name_max")
                        ):
                            raise RuntimeError(
                                f"Cannot declare {resource.name} in {header_path}"
                            ) from exc

                        enum_prefix = resource.enum_member_name_none.rsplit("_", 1)[0] + "_"
                        name_prefix = resource.name.removesuffix("Skel")
                        skeleton_resources = [
                            candidate
                            for candidate in file._resources
                            if hasattr(candidate, "enum_member_name_none")
                            and hasattr(candidate, "enum_member_name_max")
                        ]
                        other_skeleton_prefixes = [
                            candidate.name.removesuffix("Skel")
                            for candidate in skeleton_resources
                            if candidate is not resource
                        ]
                        all_limbs = [
                            candidate
                            for candidate in file._resources
                            if candidate.__class__.__name__.endswith("LimbResource")
                        ]
                        # When skeleton names are nested (for example, a shared
                        # Twinrova skeleton alongside Kotake and Koume), assign
                        # each limb to the longest matching skeleton prefix.
                        limbs = [
                            candidate
                            for candidate in all_limbs
                            if candidate.name.startswith(name_prefix)
                            and not any(
                                len(other_prefix) > len(name_prefix)
                                and candidate.name.startswith(other_prefix)
                                for other_prefix in other_skeleton_prefixes
                            )
                        ]
                        if not limbs and len(skeleton_resources) == 1:
                            # Offset-named limb resources (such as object_tk)
                            # do not share the skeleton's symbol prefix. When
                            # the file has one skeleton, all described limbs
                            # belong to that skeleton.
                            limbs = all_limbs
                        if not limbs and len(skeleton_resources) > 1:
                            # Some objects contain several offset-named
                            # skeletons and limbs without matching symbol
                            # prefixes (for example object_mu). Their limb
                            # records are located beside their owning skeleton
                            # in the asset file; assign each record to the
                            # nearest skeleton offset so it cannot appear in
                            # multiple generated enums.
                            skeletons_with_offsets = [
                                candidate
                                for candidate in skeleton_resources
                                if isinstance(candidate.range_start, int)
                            ]
                            if len(skeletons_with_offsets) > 1 and isinstance(
                                resource.range_start, int
                            ):
                                limbs = [
                                    candidate
                                    for candidate in all_limbs
                                    if isinstance(candidate.range_start, int)
                                    and min(
                                        skeletons_with_offsets,
                                        key=lambda skeleton: abs(
                                            candidate.range_start - skeleton.range_start
                                        ),
                                    ) is resource
                                ]
                        if not limbs:
                            limbs = [
                                candidate
                                for candidate in all_limbs
                                if getattr(candidate, "enum_member_name", "").startswith(enum_prefix)
                            ]
                        limbs.sort(key=lambda candidate: candidate.range_start)
                        if not limbs:
                            # Some XML descriptors reference a skeleton whose
                            # limb records are intentionally not described.
                            # Emit only the real external struct declaration;
                            # do not invent enum values or limb ordering.
                            header.write(
                                f"extern {resource.get_c_declaration_base()};\n"
                            )
                            continue

                        resource.limbs_array_resource = SimpleNamespace(limbs=limbs)
                        try:
                            resource.write_c_declaration(header)
                        finally:
                            resource.limbs_array_resource = None
                    except Exception as exc:
                        raise RuntimeError(
                            f"Cannot declare {resource.name} in {header_path}"
                        ) from exc
                header.write(f"\n#endif /* {guard} */\n")

            emitted += 1
            print(f"Generated declarations: {header_path.relative_to(output_root)}")

    if emitted == 0:
        print("No missing headers needed generation for the selected XML paths.")
    print(f"Generated {emitted} declaration-only header(s); no ROM bytes were read.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
