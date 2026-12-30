#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Offline source checks and optional inspections of decoded phone artifacts."""
import argparse
from pathlib import Path
import plistlib
from xml.etree import ElementTree as ET

MODULE = Path(__file__).resolve().parents[2] / "Source" / "ExtendedMetaMobile"
ANDROID = MODULE / "Private" / "Android"
A = "{http://schemas.android.com/apk/res/android}"
TOOLS = "{http://schemas.android.com/tools}"
PROVIDER = "com.facebook.internal.FacebookInitProvider"
AD_KEYS = ("AD_ID", "ACCESS_ADSERVICES_AD_ID", "ACCESS_ADSERVICES_ATTRIBUTION",
           "ACCESS_ADSERVICES_CUSTOM_AUDIENCE", "ACCESS_ADSERVICES_TOPICS")
ANDROID_KEYS = ("AutoInitEnabled", "AutoLogAppEventsEnabled", "AdvertiserIDCollectionEnabled",
                "AutoLogMetaDataEnabled", "AutoLogProductImprovementEnabled")
APPLE_KEYS = ("FacebookAutoLogAppEventsEnabled", "FacebookAdvertiserIDCollectionEnabled",
              "FBSDKAutoLogMetaDataEnabled", "FBSDKAutoLogProductImprovementEnabled", "FBSDKAemAutoSetupEnabled")


def check(ok, what):
    if not ok:
        raise SystemExit("Mobile verification failed — " + what)


def android(root, packaged):
    settings = {n.get(A + "name"): n.get(A + "value") for n in root.iter("meta-data")}
    for key in ANDROID_KEYS:
        check(settings.get("com.facebook.sdk." + key) == "false", key)
    init = [n for n in root.iter("provider") if n.get(A + "name") == PROVIDER]
    if packaged:
        check(not init, "FacebookInitProvider survived manifest merge")
    else:
        check(len(init) == 1 and init[0].get(TOOLS + "node") == "remove", "provider removal missing")
    permissions = {n.get(A + "name", "").split(".")[-1]: n.get(TOOLS + "node") for n in root.iter("uses-permission")}
    for key in AD_KEYS:
        check(key not in permissions if packaged else permissions.get(key) == "remove", key)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--android", type=Path, help="Decoded merged manifest for a Facebook-enabled phone package")
    parser.add_argument("--ios", type=Path, help="Built Facebook-enabled .app directory")
    parser.add_argument("--photos", action="store_true", help="Check the photo-sharing authority in the decoded Android manifest")
    parser.add_argument("--dialogs", action="store_true", help="Require the Facebook callback scheme in the .app")
    args = parser.parse_args()
    root = ET.Element("root")
    for file in sorted(ANDROID.glob("*_UPL.xml")):
        upl = ET.parse(file).getroot()
        for copy in upl.iter("copyFile"):
            path = ANDROID / copy.get("src").removeprefix("$S(PluginDir)/")
            check(path.is_file() and copy.get("dst").endswith("/" + path.name), "missing staged Java file")
        root.append(upl)
    android(root, False)
    apple = ET.parse(MODULE / "Private" / "IOS" / "Mobile_UPL.xml").getroot()
    children = list(apple.find("./iosPListUpdates/addElements"))
    settings = {key.text: value.tag for key, value in zip(children[::2], children[1::2])}
    for key in APPLE_KEYS:
        check(settings.get(key) == "false", key)
    ios = (MODULE / "Private" / "IOS" / "EMetaIOS.mm").read_text()
    # 19.1.0 rejects mutation of SDK Settings before the application delegate configures dependencies.
    setup = ios.index("didFinishLaunchingWithOptions:nil")
    check(ios.index("NSUserDefaults.standardUserDefaults") < setup < ios.index("FBSDKSettings.sharedSettings"),
          "CoreKit initialization must be between persisted-default checks and runtime setters")
    for key in APPLE_KEYS:
        check(f'@"{key}"' in ios[:setup], f"missing startup preflight for {key}")
    java_entry = (ANDROID / "MetaMobile.java").read_text()
    bootstrap = java_entry.index("FacebookSdk.sdkInitialize(")
    for key in ANDROID_KEYS:
        check(java_entry.index(f"FacebookSdk.set{key}(false)") < bootstrap, f"late privacy setting {key}")
    check(java_entry.index("FacebookSdk.fullyInitialize()") > bootstrap, "Android initialization order")
    check("if (!starting || generation != attempt) return;" in java_entry and "UI.postDelayed" in java_entry,
          "Android initialization callbacks need an expiry guard")
    check("void cancel(long id)" in java_entry and '"cancel", "(J)V"' in (ANDROID / "EMetaAndroid.cpp").read_text(),
          "missing native cancellation hook")
    for name in ("MetaMobile", "MetaTestAds"):
        java = (ANDROID / f"{name}.java").read_text()
        cpp = (ANDROID / ("EMetaAndroid.cpp" if name == "MetaMobile" else "EMetaTestAds.cpp")).read_text()
        for method in ("active", "result"):
            check(f" {method}(long " in java and f"Java_com_moonpunch_extendedmeta_{name}_{method}" in cpp,
                  f"{name}.{method} JNI mismatch")
    photos = [n for n in root.iter("provider") if n.get(A + "name") == "com.facebook.FacebookContentProvider"]
    prefix = "com.facebook.app.FacebookContentProvider"
    check(len(photos) == 1 and photos[0].get(A + "authorities") == prefix + "__APP_ID__", "photo provider template")
    if args.photos and not args.android:
        parser.error("--photos requires --android")
    if args.android:
        merged = ET.parse(args.android).getroot()
        android(merged, True)
        if args.photos:
            providers = [n for n in merged.iter("provider") if n.get(A + "name") == "com.facebook.FacebookContentProvider"]
            check(len(providers) == 1 and providers[0].get(A + "exported") == "true", "missing photo provider")
            authority = providers[0].get(A + "authorities", "")
            check(authority.startswith(prefix) and authority[len(prefix):].isdecimal(), "invalid photo authority")
    if args.ios:
        data = plistlib.loads((args.ios / "Info.plist").read_bytes())
        for key in APPLE_KEYS:
            check(data.get(key) is False, key)
        check(data.get("FacebookAppID", "").isdecimal() and data.get("FacebookClientToken"), "incomplete app configuration")
        if args.dialogs:
            schemes = [s for item in data.get("CFBundleURLTypes", []) for s in item.get("CFBundleURLSchemes", [])]
            check(schemes.count("fb" + data["FacebookAppID"]) == 1, "missing or duplicate callback scheme")
        frameworks = args.ios / "Frameworks"
        names = ["FBAEMKit", "FBSDKCoreKit_Basics", "FBSDKCoreKit"]
        optional = [name for name in ("FBSDKLoginKit", "FBSDKShareKit") if (frameworks / (name + ".framework")).exists()]
        if args.dialogs:
            check(bool(optional), "missing login or sharing framework")
        for name in names + optional:
            directory = frameworks / (name + ".framework")
            check((directory / name).is_file() and (directory / "PrivacyInfo.xcprivacy").is_file(), name)
            check(isinstance(plistlib.loads((directory / "PrivacyInfo.xcprivacy").read_bytes()), dict), name)
    print("Mobile source checks passed", "plus decoded Android" if args.android else "", "plus iOS bundle" if args.ios else "")


if __name__ == "__main__":
    main()
