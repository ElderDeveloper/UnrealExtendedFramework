#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Offline checks against downloaded Android AARs and installed iOS headers. Never fetches SDKs."""
import argparse
import hashlib
import os
from pathlib import Path
import plistlib
import re
import subprocess
import tempfile
from zipfile import ZipFile

from check_mobile import ANDROID, MODULE, check


# The names are local fixture aliases. See README for artifact coordinates.
AARS = {
    "facebook-core": "470fed1a986f73138086f0d8282e0bc6d405308a22fe419851678601a42746a6",
    "facebook-common": "1b08d85cf3bcecfba7949fd066f2f337e160cbdd4be3613653d01b1f55163655",
    "facebook-login": "2cc6fd03508a8daf0a1905c95299a4800c2ab6a2b49dd228f489ec1e77a81592",
    "facebook-share": "a433108d9d4da2df29b6b1228b4bf1b6b53100dc2bf75f8a82db192f2e4d0695",
    "activity": "ecc119262530a6e2f9f373207e472d476306bed3d4b216fe61b1ea42e3bef688",
    "fragment": "df7ba73f377dbd7ccd28b112afd08d28b60ec2c6bc91ec658609c845442ace08",
    "ads-api": "06d4f0c365ae97321ba40eeaa2c346cea26cd58930bca7bf2e91ef18daa114dc",
    "mediation": "4eb9645b845ed5c379c1c7501e7ac919cacb15f65f0fc5f61d7382dbaad56b64",
    "play-services-ads": "03d99f46aff2d947143073c9bc2fd3630e17e8701105941920a2c8ace9c448c2",
    "play-services-basement": "deb9aea6c5a1874442baa5341117c0c71ce05a729c26fff555cb11f4be0e46e6",
    "fan": "db06e6a9735da8cf0da9c0ddcd3679205ebc64b646f34cf348bb9130bd8043af",
}


def verify_file(path, expected):
    check(hashlib.sha256(path.read_bytes()).hexdigest() == expected, f"unexpected {path.name}")
    return path


def compile_android(cache, work):
    compiler = verify_file(cache / "ecj.jar", "29f6d3918ee02db4400c103bc25dd90a22491c3a395867d9393070cb96a7dd29")
    kotlin = verify_file(cache / "kotlin.jar", "263bdc679e1f62012db7b091796279b6d71cf36f4797a98ff1ace05835f201c8")
    # Supply an official Android platform jar, or use only the framework/JSON classes from Robolectric.
    platform = cache / "android-platform.jar"
    if not platform.exists():
        source = verify_file(cache / "android-modern.jar", "5e63d4c7f2c691afed648bf0675e0b0a76d19f0e23d93705f4faf9ed3b2734de")
        platform = work / "framework.jar"
        with ZipFile(source) as src, ZipFile(platform, "w") as dst:
            for name in src.namelist():
                if name.startswith(("android/", "org/json/")) and name.endswith(".class"):
                    dst.writestr(name, src.read(name))
    for name, digest in AARS.items():
        with ZipFile(verify_file(cache / (name + ".aar"), digest)) as archive:
            (work / (name + ".jar")).write_bytes(archive.read("classes.jar"))
    core = ["facebook-core"]
    dialogs = core + ["facebook-common", "activity", "fragment"]
    ads = ["ads-api", "mediation", "fan", "play-services-ads", "play-services-basement"]
    for label, dependencies, sources in [
        ("Events", core, ["Mobile"]),
        ("Login", dialogs + ["facebook-login"], ["Mobile", "Login"]),
        ("Sharing", dialogs + ["facebook-share"], ["Mobile", "Share"]),
        ("Ads", ads, ["TestAds"]),
        ("All", list(AARS), ["Mobile", "Login", "Share", "TestAds"]),
    ]:
        cp = [kotlin, platform, *(work / (name + ".jar") for name in dependencies)]
        subprocess.run(["java", "-jar", str(compiler), "-17", "-proc:none", "-classpath",
                        os.pathsep.join(map(str, cp)), "-d", str(work / label),
                        *(str(ANDROID / f"Meta{source}.java") for source in sources)], check=True)
        print("Java compilation passed for", label)
    cp = os.pathsep.join([str(work / "All"), *map(str, cp)])
    subprocess.run(["java", "-jar", str(compiler), "-17", "-proc:none", "-classpath", cp,
                    "-d", str(work / "All"), str(Path(__file__).with_name("StartupQueueTest.java"))], check=True)
    subprocess.run(["java", "-classpath", cp, "com.moonpunch.extendedmeta.StartupQueueTest"], check=True)


def headers_ios(sdk):
    implementation = (MODULE / "Private/IOS/EMetaIOS.mm").read_text()
    names = re.findall(r'#import <(FB[^/]+)/([^>]+)>', implementation)
    check(len(names) >= 8, "missing Facebook kit imports")
    headers = []
    for name, header in names:
        framework = sdk / f"{name}.xcframework" / "ios-arm64" / f"{name}.framework"
        check((framework / name).is_file(), f"missing ARM64 {name} binary")
        check(isinstance(plistlib.loads((framework / "PrivacyInfo.xcprivacy").read_bytes()), dict), f"invalid {name} privacy manifest")
        check((framework / "Headers" / header).is_file(), f"missing {header}")
        headers.extend(p.read_text() for p in (framework / "Headers").glob("*.h"))
    declaration = " ".join(" ".join(headers).split())
    for symbol in ("isMetaDataCollectionEnabled", "isAutoLogProductImprovementEnabled",
                   "isAdvertiserIDCollectionEnabled", "isAutoLogAppEventsEnabled",
                   "currentAuthenticationToken", "FBSDKShareDialogModeNative", "FBSDKLoginTrackingLimited"):
        check(symbol in declaration and symbol in implementation, f"missing Apple SDK symbol {symbol}")
    for selector in ("application:didFinishLaunchingWithOptions:", "application:openURL:sourceApplication:annotation:",
                     "logPurchase:currency:parameters:", "logEvent:parameters:", "initWithPermissions:tracking:nonce:",
                     "logInFromViewController:configuration:completion:", "initWithImage:isUserGenerated:",
                     "initWithViewController:content:delegate:"):
        words = selector.rstrip(":").split(":")
        pattern = r"[^;{}]*?".join(r"\b" + word + ":" for word in words)
        check(re.search(pattern, declaration) and re.search(pattern, implementation), f"missing Apple selector {selector}")
    print("iOS 19.1.0 device framework imports, privacy manifests and selected Objective-C declarations passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--android-cache", type=Path)
    parser.add_argument("--ios-sdk", type=Path)
    args = parser.parse_args()
    if not args.android_cache and not args.ios_sdk:
        parser.error("Provide at least one SDK location")
    if args.ios_sdk:
        headers_ios(args.ios_sdk)
    if args.android_cache:
        with tempfile.TemporaryDirectory() as directory:
            compile_android(args.android_cache, Path(directory))
