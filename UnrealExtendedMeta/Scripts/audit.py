#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Offline package and project guard. Reports only paths and rule IDs, never matched values."""
from __future__ import annotations
import argparse
import json
import pathlib
import plistlib
import re
import subprocess
import sys
import xml.etree.ElementTree as ET
import zipfile

P = pathlib.Path
NS = "{http://schemas.android.com/apk/res/android}"
BAD_KEYS = re.compile(rb"(?im)^[ \t]*(?:(?:Meta|Oculus|Facebook)?AppSecret|OculusPassword|(?:Meta|Capi|Graph)AccessToken|PrivateKey|ServerBearer|EMETA_(?:(?:COMMERCE|DECISION|EVENTS)_KEY|QUEST_SECRET|GRAPH_TOKEN|SERVER_BEARER))\s*=[ \t]*[^\s;#]")
SECRET = re.compile(rb"(?i)OC\|[0-9]{3,}\|[A-Za-z0-9_-]{10,}|-----BEGIN (?:RSA |EC )?PRIVATE KEY-----|EMETA_DUMMY_SERVER_CREDENTIAL|EMETA_TEST_APP_ID|ca-app-pub-3940256099942544")
SERVER = (b"graph.oculus.com/user_nonce_validate", b"EMETA_SERVER_BEARER",
          b"EMETA_COMMERCE_KEY", b"EMETA_DECISION_KEY", b"EMETA_EVENTS_KEY",
          b"EMETA_QUEST_SECRET", b"EMETA_GRAPH_TOKEN")
IOS_FLAGS = ("FacebookAutoLogAppEventsEnabled", "FacebookAdvertiserIDCollectionEnabled",
             "FBSDKAutoLogMetaDataEnabled", "FBSDKAutoLogProductImprovementEnabled", "FBSDKAemAutoSetupEnabled")
ANDROID_FLAGS = ("AutoInitEnabled", "AutoLogAppEventsEnabled", "AdvertiserIDCollectionEnabled",
                 "AutoLogMetaDataEnabled", "AutoLogProductImprovementEnabled")

def check_stream(stream, label, errors, client=True):
    carry = b""
    while True:
        part = stream.read(1024 * 1024)
        if not part:
            break
        data = carry + part
        # Also catch embedded UTF-16 literals in executable sections.
        plain = data.replace(b"\x00", b"")
        if SECRET.search(plain) or BAD_KEYS.search(plain):
            errors.add(f"{label}: server secret, test marker or sample ID")
        if client and b"Extended.Meta.Smoke" in plain:
            errors.add(f"{label}: development command in release artifact")
        if client and any(token in plain for token in SERVER):
            errors.add(f"{label}: server component in client artifact")
        carry = data[-4096:]

def config_issues(folder):
    if not folder.is_dir():
        return {"Config directory unavailable"}
    errors = set()
    found = False
    for path in folder.rglob("*.ini"):
        found = True
        with path.open("rb") as stream:
            check_stream(stream, path.name, errors, client=False)
        raw = path.read_bytes()
        encoding = "utf-16" if raw.startswith((b"\xff\xfe",b"\xfe\xff")) else "utf-8-sig"
        section = ""
        for line in raw.decode(encoding,errors="replace").splitlines():
            line = line.strip()
            if line.startswith("["):
                section = line.lower()
                continue
            if line.startswith((";","#")):
                continue
            key, _, value = line.partition("=")
            if ("extendedmeta" in section or "onlinesubsystemoculus" in section) and value.strip() and any(
                    marker in key.lower() for marker in ("secret", "password", "accesstoken", "privatekey", "bearer")):
                errors.add(f"{path.name}: credential in Meta settings")
    if not found:
        errors.add("No config files inspected")
    return errors

def android(xml, profile, package, errors, facebook):
    root = ET.fromstring(xml)
    if root.get("package") != package:
        errors.add("Android package mismatch")
    app = root.find("application")
    sdk = root.find("uses-sdk")
    if app is None or sdk is None:
        errors.add("Manifest missing application or SDK declaration")
        return
    if app.get(NS+"debuggable","false").lower() != "false":
        errors.add("Debuggable application")
    target = int(sdk.get(NS+"targetSdkVersion", "0"))
    if profile == "Mobile" and target < 36:
        errors.add("Phone target below 36")
    if profile == "Quest" and (target != 34 or not 29 <= int(sdk.get(NS+"minSdkVersion","0")) <= 34):
        errors.add("Quest SDK range mismatch")
    if profile != "Quest" and any("com.oculus" in str(v) for node in root.iter() for v in node.attrib.values()):
        errors.add("Quest declarations in non-Quest package")
    for node in root.iter():
        name = node.get(NS+"name", "")
        if node.tag == "provider" and name.endswith("FacebookInitProvider"):
            errors.add("Early FacebookInitProvider")
        if node.tag.startswith("uses-permission") and ("ACCESS_ADSERVICES" in name or name.endswith(".AD_ID")):
            errors.add("Advertising permission requires separate review")
        if not facebook and name.startswith("com.facebook."):
            errors.add("Facebook manifest declarations excluded")
    if facebook:
        for flag in ANDROID_FLAGS:
            values = [n.get(NS+"value") for n in app.findall("meta-data") if n.get(NS+"name")=="com.facebook.sdk."+flag]
            if values != ["false"]:
                errors.add(f"Android unsafe or missing {flag}")

def ios(data, package, errors, facebook, app_id, callbacks):
    info = plistlib.loads(data)
    if info.get("CFBundleIdentifier") != package:
        errors.add("Bundle ID mismatch")
    if facebook:
        for flag in IOS_FLAGS:
            if info.get(flag) is not False:
                errors.add(f"iOS unsafe or missing {flag}")
        if not app_id or str(info.get("FacebookAppID")) != app_id or not info.get("FacebookClientToken"):
            errors.add("Incorrect Facebook client configuration")
        schemes = [s for group in info.get("CFBundleURLTypes",[]) for s in group.get("CFBundleURLSchemes",[])]
        if callbacks and schemes.count("fb" + (app_id or "")) != 1:
            errors.add("Facebook callback scheme missing or duplicated")
    elif any(k.startswith(("FBSDK","Facebook")) for k in info):
        errors.add("Unexpected Facebook settings")

def manifest_from_artifact(artifact, bundletool):
    if artifact.suffix.lower() == ".aab":
        if not bundletool:
            raise ValueError("AAB needs --bundletool pointing to bundletool.jar")
        cmd = ["java", "-jar", str(bundletool), "dump", "manifest", "--bundle="+str(artifact), "--module=base"]
    else:
        cmd = ["apkanalyzer", "manifest", "print", str(artifact)]
    return subprocess.run(cmd, capture_output=True, timeout=120, check=True).stdout

def audit(artifact, profile, package, app_id=None, callbacks=False, bundletool=None, ads_only=False):
    errors = set()
    if artifact.suffix.lower() not in (".ipa", ".apk", ".aab"):
        raise ValueError("Unsupported package type")
    facebook = profile == "Mobile" and not ads_only
    if not package or "." not in package:
        errors.add("Specify the registered package or bundle ID")
    with zipfile.ZipFile(artifact) as z:
        names = z.namelist()
        if len(names) != len(set(names)):
            errors.add("Duplicate archive members")
        ipa = artifact.suffix.lower() == ".ipa"
        loaders = [n for n in names if n.endswith("libovrplatformloader.so")]
        if (profile == "Quest" and (len(loaders) != 1 or "/arm64-v8a/" not in loaders[0])) or (profile != "Quest" and loaders):
            errors.add("Wrong Quest loader selection")
        if ipa:
            if profile == "Quest":
                errors.add("Quest requires Android")
            main = [n for n in names if re.fullmatch(r"Payload/[^/]+\.app/Info\.plist",n)]
            if len(main) != 1:
                errors.add("Expected one application bundle")
            else:
                ios(z.read(main[0]), package, errors, facebook, app_id, callbacks)
                app_root = main[0][:-len("Info.plist")]
                provision = app_root + "embedded.mobileprovision"
                if provision in names and re.search(rb"<key>get-task-allow</key>\s*<true\s*/>", z.read(provision)):
                    errors.add("Development provisioning entitlement")
                for sdk in ("FBSDKCoreKit", "FBSDKCoreKit_Basics", "FBAEMKit", "FBSDKLoginKit", "FBSDKShareKit"):
                    directory = f"{app_root}Frameworks/{sdk}.framework/"
                    present = any(n.startswith(directory) for n in names)
                    if facebook and (present or sdk not in ("FBSDKLoginKit", "FBSDKShareKit")):
                        if directory+sdk not in names or directory+"PrivacyInfo.xcprivacy" not in names:
                            errors.add(f"{sdk} binary or privacy manifest missing")
                        elif not isinstance(plistlib.loads(z.read(directory+"PrivacyInfo.xcprivacy")),dict):
                            errors.add(f"{sdk} invalid privacy manifest")
                    elif present:
                        errors.add("Unexpected iOS Facebook framework")
        else:
            android(manifest_from_artifact(artifact,bundletool), profile, package, errors, facebook)
            # R8 rules preserve the host JNI bridge. Inspect all splits, not just classes.dex.
            present = False
            for n in names:
                if re.search(r"(^|/)classes\d*\.dex$",n):
                    dex = z.read(n)
                    present |= b"Lcom/moonpunch/extendedmeta/MetaMobile;" in dex
                    if not facebook and b"Lcom/facebook/FacebookSdk;" in dex:
                        errors.add("Unexpected Facebook SDK in DEX")
                    if b"Lcom/moonpunch/extendedmeta/MetaTestAds;" in dex:
                        errors.add("Test ad bridge in release package")
            if bool(present) != facebook:
                errors.add("Wrong Android bridge selection")
        for n in names:
            if n.endswith("/"):
                continue
            if ("/Resources/Server/" in "/"+n or "ExtendedMetaTesting" in n or n.endswith("meta_service.py")
                or "ExtendedMetaServer" in n or ("/Resources/Identity/" in "/"+n and n.endswith(".py"))):
                errors.add("Test or server resource included")
            with z.open(n) as f:
                check_stream(f, n, errors)
    return errors

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--config", type=P)
    ap.add_argument("--package", help="registered package name or bundle identifier")
    ap.add_argument("--profile", choices=["Mobile","Quest","Off"])
    ap.add_argument("--artifact", type=P)
    ap.add_argument("--app-id")
    ap.add_argument("--callbacks", action="store_true")
    ap.add_argument("--ads-only", action="store_true")
    ap.add_argument("--bundletool", type=P)
    a = ap.parse_args()
    if not a.config and not a.artifact:
        ap.error("provide --config and/or --artifact")
    if a.artifact and not (a.package and a.profile):
        ap.error("artifact needs --package and --profile")
    errors = config_issues(a.config) if a.config else set()
    if a.artifact:
        errors.update(audit(a.artifact,a.profile,a.package,a.app_id,a.callbacks,a.bundletool,a.ads_only))
    print(json.dumps({"pass":not errors,"errors":sorted(errors)},indent=2))
    return int(bool(errors))

if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, zipfile.BadZipFile, ET.ParseError, ValueError, subprocess.SubprocessError, plistlib.InvalidFileException) as exc:
        sys.exit("Audit could not complete: "+type(exc).__name__+". Check the artifact, apkanalyzer or bundletool.")
