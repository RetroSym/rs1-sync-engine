# rs1-sync-engine

Reusable parts of [RetroSync](https://github.com/RetroSym/RetroSync), which syncs folders between Nokia S60 3rd Edition phones (N82, N79, N95, E71 and others, FP1 and FP2) and an Android phone or a computer over Wi-Fi.

This repo holds the engines and the protocol, so you can reuse them in your own sync tool:

| Folder | What | Language |
|---|---|---|
| `protocol/PROTOCOL.md` | The RS/1 wire protocol (plain text over TCP, resumable transfers, conflict copies, trash and versions) | spec |
| `cpp/engine` | Portable sync engine (no STL, builds as C++98 with GCCE 3.4 for Symbian and with g++ on a PC), config and folder handling, QR scanner glue | C++98, C99 |
| `cpp/third_party/quirc` | The quirc QR decoder with two local patches (see `cpp/THIRD-PARTY.md`) | C (ISC) |
| `cpp/pc` | POSIX platform layer and two small CLIs used by the tests | C++ |
| `kotlin/engine` | The RS/1 server engine of the Android app (plain Kotlin/JVM, no Android classes), plus a runnable fat jar | Kotlin |
| `pc/retrosyncd.py` | Reference RS/1 server for a computer (one Python 3 file) | Python 3 |
| `python/rssync.py` | Reference client engine for Python 2.2 / PyS60 | Python |
| `cpp/tests`, `tests` | Test suites that run the engines against each other | Python |

## Status (honest version)

- **Verified on a real Nokia N82:** QR pairing, with the native app that uses this engine and the quirc glue. Nothing else in this repo has been marked as tested on a phone.
- **Verified on a PC only, against the real protocol:** file sync in both directions, conflicts, trash, resume, folder browsing, mirror-delete, and the Kotlin server. Test counts: 46 QR tests, 40 native engine tests, 14 network tests, 16 folder tests, 31 mirror-delete tests, 37 Android-server end-to-end tests (Kotlin engine run headless), 29 reference sync tests, and 4 Kotlin unit-test classes (34 tests).
- **Security:** RS/1 is not encrypted. A shared key identifies the phone, but traffic is plain TCP. Use it on a Wi-Fi you trust.

## Run the tests

```sh
sh cpp/tests/run.sh                 # builds the C++ engine and quirc, runs 147 tests (needs g++, gcc, python3)
python3 tests/test_sync.py          # Python reference engine against retrosyncd.py
(cd kotlin && ./gradlew :engine:fatJar :engine:test)   # needs JDK 17+ and network for Gradle
python3 tests/test_sync_android.py  # same suite against the Kotlin server (build the jar first)
```

`SAN="-fsanitize=address,undefined" sh cpp/tests/run.sh` runs the C++ tests under ASan and UBSan.
The mirror-delete tests also run against the Kotlin jar when `kotlin/engine/build/libs/engine-all.jar` exists.

## Using the C++ engine

Implement `rs_platform.h` (sockets, files, clock) for your target, then drive `rs_engine`. `cpp/pc/rs_posix.cpp` is a complete POSIX example and `cpp/pc/rssync_cli.cpp` shows a full sync. The engine uses no exceptions or RTTI and avoids the STL, so it builds with old toolchains. For Symbian, see the [S60 toolchain](https://github.com/RetroSym/symbian-s60v3-toolchain); the Symbian build is part of the RetroSync app repo and was not rebuilt from this layout.

Finding the server on any network (1.1.0): when the saved address does not answer, `rs_locate()` asks on every route that can reach it (UDP broadcast, this network's broadcast address, the gateway, which is the Android phone when the client is on its hotspot, and the saved address), then logs in with the pairing key to each server that answers, so only the right server counts. `rs_sync_folder()` does this once per run, resumes a dropped connection twice at most, and skips straight to the search when the saved address is not on the current network (`rs_off_net()`). Implement `RsPlatform::LocalNet()` for this; `cpp/tests/test_network.py` covers moved servers, a hotspot gateway, a wrong key and dropped connections. Not yet tried on a phone.

QR: `qr_scan.h` decodes a camera frame and parses the pairing payload; `cpp/engine/qr_libc` has small C library shims so quirc builds without a C library on the phone.

## Using the Kotlin server

`kotlin/engine` has no Android dependency: `Server`, `Wire`, `Folder`, `Pairing`, `Devices`, `QrLayout`, and `LanAddrs` (which of a phone's addresses a client on the same network can reach: Wi-Fi, its own hotspot, USB or Ethernet, never mobile data or VPN). `java -jar engine-all.jar` runs it headless (used by the tests).

## Test data

All keys, device ids and addresses in the tests are synthetic (for example key `0123456789abcdef0123456789abcdef`, documentation address `192.168.1.23`). No real captures, logs or credentials are included.

## Credit

If you build on this, a link back to this repository is appreciated.

## Licence

MIT, see `LICENSE`. quirc is ISC licensed, Copyright (C) 2010-2012 Daniel Beer, and keeps its own `cpp/third_party/quirc/LICENSE`. See `cpp/THIRD-PARTY.md`.
