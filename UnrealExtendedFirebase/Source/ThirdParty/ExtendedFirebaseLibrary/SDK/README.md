# Firebase C++ SDK drop-in folder

`UnrealExtendedFirebase` compiles and runs without the Firebase C++ SDK on desktop and Linux using its built-in REST back end. To enable the native C++ SDK (required for Android and iOS, and optional for desktop PIE development workflows), supply the official SDK in one of two ways:

1. **Drop-in (per project / checkout):** extract the contents of `firebase_cpp_sdk/` directly into this folder so `SDK/include/firebase/app.h` exists.
2. **Environment variable (shared across projects / CI):** extract the SDK anywhere and set `FIREBASE_CPP_SDK_DIR` to the folder containing `include/firebase/app.h`.

Never commit the SDK binaries or headers to Git (`SDK/.gitignore` excludes everything except `README.md` and `.gitignore`).

## Pinned and tested versions

| SDK Version | Release Date | Status | Notes |
|:--|:--|:--|:--|
| **14.2.0** | 2026-11-17 | Pinned / Minimum (`EFB_SDK_MIN_VERSION = 140200`) | Bundles curl 8.23.0 with OS TLS trust stores and WebSocket RTDB; matches Firebase Apple SDK 13.2.0 and Android BoM 35.2.0. |

Download link:

- `https://dl.google.com/firebase/sdk/cpp/firebase_cpp_sdk_14.2.0.zip`
- Release notes: `https://firebase.google.com/support/release-notes/cpp-relnotes`

## Expected layout

```text
SDK/
├── include/
│   └── firebase/
│       ├── app.h
│       ├── version.h
│       └── ...
├── libs/
│   ├── windows/VS2019/MD/x64/Release/firebase_app.lib (and product libs)
│   ├── darwin/universal/
│   ├── android/arm64-v8a/
│   ├── android/x86_64/
│   └── ios/universal/
├── Android/firebase_dependencies.gradle
└── xcframeworks/
```

## Licensing

The Firebase C++ SDK is licensed under the Apache License 2.0 and bundles third-party libraries (curl, BoringSSL, zlib, flatbuffers, leveldb, snappy, nanopb, and for Firestore: gRPC, abseil, c-ares, re2). Games linking the native SDK must include the SDK's `LICENSE` and third-party notices with their own notices (see `ExtendedFirebaseLibrary.tps`).
