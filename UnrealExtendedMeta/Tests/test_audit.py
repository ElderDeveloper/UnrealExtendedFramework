# Copyright Moon Punch Games. All Rights Reserved.
import io
import pathlib
import plistlib
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1]/"Scripts"))
import audit

class PackageTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.root = pathlib.Path(self.folder.name)
        self.plist = dict.fromkeys(audit.IOS_FLAGS,False)
        self.plist.update(CFBundleIdentifier="com.game.test", FacebookAppID="123",FacebookClientToken="sample",
                          CFBundleURLTypes=[{"CFBundleURLSchemes":["fb123"]}])

    def apk(self, quest=False, unsafe="", bad=False, extra=None):
        path = self.root/"app.apk"
        with zipfile.ZipFile(path,"w") as z:
            if extra:
                z.writestr(*extra)
            if quest:
                z.writestr("lib/arm64-v8a/libovrplatformloader.so",b"")
            else:
                z.writestr("classes2.dex",b"Lcom/moonpunch/extendedmeta/MetaMobile;")
            if bad:
                z.writestr("lib/arm64-v8a/libUnreal.so","EMETA_DUMMY_SERVER_CREDENTIAL".encode("utf-16le"))
        tags = "" if quest else "".join(f'<meta-data android:name="com.facebook.sdk.{f}" android:value="false"/>' for f in audit.ANDROID_FLAGS)
        xml = f'<manifest xmlns:android="{audit.NS[1:-1]}" package="com.game.test"><uses-sdk android:minSdkVersion="32" android:targetSdkVersion="{34 if quest else 36}"/><application>{tags}{unsafe}</application></manifest>'
        with patch("audit.manifest_from_artifact",return_value=xml):
            return audit.audit(path,"Quest" if quest else "Mobile","com.game.test")
    def test_mobile(self):
        self.assertFalse(self.apk())
    def test_quest(self):
        self.assertFalse(self.apk(True))
    def test_autostart(self):
        self.assertTrue(self.apk(unsafe='<provider android:name="com.facebook.internal.FacebookInitProvider"/>'))
    def test_duplicate_metadata(self):
        self.assertTrue(self.apk(unsafe='<meta-data android:name="com.facebook.sdk.AutoInitEnabled" android:value="false"/>'))
    def test_mixed_encoding_secret(self):
        path = self.root/"CustomEngine.ini"
        path.write_text("[/Script/ExtendedMeta.EMetaSettings]\nAccessToken=not-real",encoding="utf-16")
        self.assertTrue(audit.config_issues(self.root))
        path.write_text("[Game]\nEMETA_COMMERCE_KEY=not-real")
        self.assertTrue(audit.config_issues(self.root))
        path.write_text("[Game]\nEMETA_COMMERCE_KEY=\nName=public")
        self.assertFalse(audit.config_issues(self.root))
    def test_binary_leak(self):
        self.assertTrue(self.apk(bad=True))
    def test_split_ad_bridge(self):
        self.assertTrue(self.apk(extra=("classes3.dex",b"Lcom/moonpunch/extendedmeta/MetaTestAds;")))
    def test_wrong_arch(self):
        self.assertTrue(self.apk(extra=("lib/x86/libovrplatformloader.so",b"")))
    def test_debug_provision(self):
        path = self.root/"debug.ipa"
        with zipfile.ZipFile(path,"w") as z:
            z.writestr("Payload/Game.app/Info.plist", plistlib.dumps({"CFBundleIdentifier":"com.game.test"}))
            z.writestr("Payload/Game.app/embedded.mobileprovision", b"<key>get-task-allow</key>\n<true/>")
        self.assertIn("Development provisioning entitlement",audit.audit(path,"Off","com.game.test"))
    def test_empty_config(self):
        self.assertTrue(audit.config_issues(self.root))
    def test_wrong_permissions(self):
        self.assertTrue(self.apk(True, '<uses-permission android:name="com.google.android.gms.permission.AD_ID"/>'))
    def test_ini(self):
        p = self.root/"DefaultEngine.ini"
        p.write_text("FacebookClientToken=public\n")
        self.assertFalse(audit.config_issues(self.root))
        p.write_text("OculusPassword=not-a-real-value\n")
        err = audit.config_issues(self.root)
        self.assertTrue(err)
        self.assertNotIn("not-a-real-value",str(err))
    def test_ipa(self):
        path = self.root/"game.ipa"
        with zipfile.ZipFile(path,"w") as z:
            z.writestr("Payload/Game.app/Info.plist", plistlib.dumps(self.plist,fmt=plistlib.FMT_BINARY))
            for sdk in ("FBSDKCoreKit","FBSDKCoreKit_Basics","FBAEMKit"):
                directory = f"Payload/Game.app/Frameworks/{sdk}.framework/"
                z.writestr(directory+sdk,b"")
                z.writestr(directory+"PrivacyInfo.xcprivacy",plistlib.dumps({}))
        self.assertFalse(audit.audit(path,"Mobile","com.game.test","123",True))
        self.assertTrue(audit.audit(path,"Off","com.game.test"))
    def test_missing_privacy(self):
        path = self.root/"unsigned.ipa"
        with zipfile.ZipFile(path,"w") as z:
            z.writestr("Payload/Game.app/Info.plist",plistlib.dumps(self.plist))
            z.writestr("Payload/Game.app/Frameworks/FBSDKCoreKit.framework/FBSDKCoreKit",b"")
        self.assertIn("FBSDKCoreKit binary or privacy manifest missing",audit.audit(path,"Mobile","com.game.test","123"))
    def test_tracking_and_callbacks(self):
        self.plist.update(FacebookAutoLogAppEventsEnabled=True, CFBundleURLTypes=[])
        errors=set()
        audit.ios(plistlib.dumps(self.plist),"com.game.test",errors,True,"123",True)
        self.assertEqual(len(errors),2)
    def test_ios_aem_and_duplicate_scheme(self):
        self.plist.pop("FBSDKAemAutoSetupEnabled")
        self.plist["CFBundleURLTypes"].append({"CFBundleURLSchemes":["fb123"]})
        errors=set()
        audit.ios(plistlib.dumps(self.plist),"com.game.test",errors,True,"123",True)
        self.assertEqual(len(errors),2)
    def test_release_command(self):
        for name in ("Extended.Meta.Smoke","EMETA_DECISION_KEY"):
            errors=set()
            audit.check_stream(io.BytesIO(name.encode("utf-16le")),"native",errors)
            self.assertTrue(errors)
    def test_boundary(self):
        errors=set()
        audit.check_stream(io.BytesIO(b"."*(1024*1024-5)+b"EMETA_DUMMY_SERVER_CREDENTIAL"),"archive",errors)
        self.assertTrue(errors)
