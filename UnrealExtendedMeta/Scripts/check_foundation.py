# Copyright Moon Punch Games. All Rights Reserved.
"""Check the Foundation copy that will be compiled or copied into a trial."""
import json
import re


def require_foundation(plugins):
    folder = plugins / "UnrealExtendedFoundation"
    descriptor = folder / "UnrealExtendedFoundation.uplugin"
    header = folder / "Source/ExtendedFoundation/Public/EFFoundationVersion.h"
    if not descriptor.is_file() or not header.is_file():
        raise ValueError(f"Missing UnrealExtendedFoundation descriptor or EFFoundationVersion.h in {folder}")

    metadata = json.loads(descriptor.read_text(encoding="utf-8-sig"))
    version = metadata.get("VersionName") if isinstance(metadata, dict) else None
    match = re.fullmatch(r"([0-9]+)\.([0-9]+)(?:\.([0-9]+))?", version) if isinstance(version, str) else None
    if not match:
        raise ValueError(f"Invalid Foundation VersionName in {descriptor}")
    declared = tuple(int(part) for part in match.groups("0"))

    source = header.read_text(encoding="utf-8-sig")
    for field, expected in zip(("MAJOR", "MINOR", "PATCH"), declared):
        values = re.findall(rf"^[ \t]*#define[ \t]+EF_FOUNDATION_VERSION_{field}[ \t]+([0-9]+)[ \t]*(?://.*)?$", source, re.M)
        if len(values) != 1 or int(values[0]) != expected:
            raise ValueError(f"Foundation {version} does not match EF_FOUNDATION_VERSION_{field} in {header}")
    if declared[0] != 1 or declared[1] < 9:
        raise ValueError(f"UnrealExtendedMeta requires Foundation 1.9 or a newer 1.x release. Found {version}.")
    return version
