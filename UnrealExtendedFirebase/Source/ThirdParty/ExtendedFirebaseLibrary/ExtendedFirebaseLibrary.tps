<?xml version="1.0" encoding="utf-8"?>
<TpsData xmlns:xsd="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance">
  <Name>Firebase C++ SDK</Name>
  <Location>/Plugins/UnrealExtendedFramework/UnrealExtendedFirebase/Source/ThirdParty/ExtendedFirebaseLibrary/SDK</Location>
  <Function>Optional native Firebase client SDK (Auth, Firestore, Realtime Database, Storage, Functions, Remote Config, App Check, Analytics, Messaging, Installations) dropped in by the developer for mobile targets and optional desktop development workflows.</Function>
  <Eula>https://github.com/firebase/firebase-cpp-sdk/blob/main/LICENSE</Eula>
  <RedistributeTo>
    <EndUserGroup>Licensees</EndUserGroup>
    <EndUserGroup>Git</EndUserGroup>
    <EndUserGroup>P4</EndUserGroup>
  </RedistributeTo>
  <LicenseFolder>None</LicenseFolder>
  <Notification>
    Firebase C++ SDK 14.2.0 (Apache License 2.0). The SDK is never committed to this repository; developers download it directly from Google.
    Prebuilt Firebase C++ SDK binaries bundle third-party components including curl (MIT/curl license), BoringSSL (ISC/OpenSSL/SSLeay), zlib (zlib license), FlatBuffers (Apache 2.0), LevelDB (BSD-3-Clause), Snappy (BSD-3-Clause), nanopb (zlib license), and for Firestore: gRPC (Apache 2.0), Abseil (Apache 2.0), c-ares (MIT), and RE2 (BSD-3-Clause).
    Android builds pull Firebase Android SDKs and Google Play services via Gradle (Apache 2.0 and Google Play services terms).
    iOS builds link Firebase Apple SDK XCFrameworks (Apache 2.0).
    Projects shipping with the native SDK must include the SDK's LICENSE and third-party notices in their own product notices.
  </Notification>
</TpsData>
