#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Fetch only the selected Meta iOS 19.1.0 frameworks, verify and install outside the source tree."""
import argparse
import hashlib
from pathlib import Path
import tempfile
from urllib.request import urlopen
from zipfile import ZipFile


ORIGIN = "https://github.com/meta/facebook-ios-sdk/releases/download/v19.1.0/"
# Pinned against the v19.1.0 release asset digests and verified with the original downloads.
SHA256 = {
    "FBSDKCoreKit_Basics": "bdc25dbd2c0c0a4438e92929a9684c4f816ea3ca7477fef4a72a6a892f856d99",
    "FBAEMKit": "2e15b7214d1681ecbd4602a8b2db9ad93e6bcb78f8049e7b20bd70bafbd9a9d3",
    "FBSDKCoreKit": "2c81567ea9e5f4e87fd129cd7aa98667476a3aa0b54cf77c5ce3d896ea0adc8d",
    "FBSDKLoginKit": "95a7086fbf8018d46b482121f5a805e6c3c6783146aaac65b11ea683693cc189",
    "FBSDKShareKit": "5e494e69f50f8f7b894ef156563d22d7a66d12b14dab693c4aee10c30a2a29d4",
}


def stage(name, directory, cache):
    filename = f"{name}-Dynamic_XCFramework.zip"
    if cache:
        data = (cache / filename).read_bytes()
    else:
        with urlopen(ORIGIN + filename, timeout=120) as response:
            data = response.read()
    if hashlib.sha256(data).hexdigest() != SHA256[name]:
        raise ValueError(f"{filename} differs from the 19.1.0 release")
    path = directory / filename
    path.write_bytes(data)
    with ZipFile(path) as archive:
        archive.extractall(directory)
    library = directory / f"{name}.xcframework"
    device = library / "ios-arm64" / f"{name}.framework"
    for required in (library / "LICENSE", library / "Info.plist", device / name, device / "PrivacyInfo.xcprivacy"):
        if not required.is_file():
            raise ValueError(f"Incomplete framework, missing {required}")
    for binary in library.glob(f"*/{name}.framework/{name}"):
        binary.chmod(0o755)
    path.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path, help="New installation directory outside this repository")
    parser.add_argument("--cache", type=Path, help="Read unmodified release archives from this folder instead of downloading")
    parser.add_argument("--login", action="store_true")
    parser.add_argument("--sharing", action="store_true")
    args = parser.parse_args()
    destination = args.destination.expanduser().resolve()
    if destination.exists() or Path(__file__).resolve().parents[3] in destination.parents:
        parser.error("Select a new SDK destination outside this repository")
    selected = ["FBSDKCoreKit_Basics", "FBAEMKit", "FBSDKCoreKit"]
    if args.login:
        selected.append("FBSDKLoginKit")
    if args.sharing:
        selected.append("FBSDKShareKit")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as temp:
        libraries = Path(temp) / "Meta"
        libraries.mkdir()
        for name in selected:
            stage(name, libraries, args.cache)
        libraries.rename(destination)
    print("Set EXTENDED_META_IOS_SDK to", destination)


if __name__ == "__main__":
    main()
