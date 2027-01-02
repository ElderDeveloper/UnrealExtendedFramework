# Copyright Moon Punch Games. All Rights Reserved.
"""Check the Foundation copy that will be compiled or copied into a trial."""
import json
from pathlib import Path
import re


def required():
    """The oldest Foundation that the runtime module compiles with."""
    source = Path(__file__).resolve().parents[1] / "Source/ExtendedMeta/Private/EMetaSubsystem.cpp"
    match = re.search(r"EF_REQUIRE_FOUNDATION_VERSION\((\d+), (\d+), ", source.read_text(encoding="utf-8-sig"))
    if not match:
        raise ValueError(f"{source} states no required Foundation")
    return int(match[1]), int(match[2])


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
    major, minor = required()
    if declared[0] != major or declared[1] < minor:
        raise ValueError(f"UnrealExtendedMeta requires Foundation {major}.{minor} or a newer {major}.x release. Found {version}.")
    return version
