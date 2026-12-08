# PodBridge: AirPods for Windows

A tiny Windows tray app that makes Apple AirPods feel at home on a Windows PC or laptop, closer to how they work on a Mac.

| | |
|---|---|
| **Size** | One portable `.exe` (about 250 KB). No installer, no .NET, no Electron |
| **Memory** | A few MB of RAM, close to 0% CPU (passive Bluetooth LE listening) |
| **Works on** | Windows 10 (1809+) and Windows 11, x64 and ARM64 |

## Features

- **Battery popup when you open the case**: a small card in the corner shows Left / Right / Case battery and charging state, like on a Mac or iPhone.
- **Connect automatically when you open the case** near your PC. No trips to Bluetooth settings.
- **One-click connect / disconnect** from the tray icon or the popup.
- **Automatic pause** when you take a pod out, and resume when you put it back (works with Spotify, browsers, Media Player and anything else that shows up in the Windows media overlay).
- **Battery in the tray tooltip**. Hover the icon to see it.
- **Start with Windows** (optional), runs silently in the tray.
- Supports AirPods 1/2/3/4, AirPods Pro / Pro 2, AirPods Max and Beats models that use Apple's chip. On AirPods Max, taking them out of the Smart Case acts like opening the case, and lifting them off your head pauses media.

## Getting started

1. **Pair your AirPods once** (Windows needs this for any Bluetooth headset):
   open the case, hold the button on the back until the light flashes white, then go to
   *Settings → Bluetooth & devices → Add device → Bluetooth* and pick your AirPods.
2. Download `PodBridge-x64.exe` (or `-ARM64` for Snapdragon laptops) from the [Releases](../../releases) page and run it. If SmartScreen warns about an unknown publisher, click *More info → Run anyway*.
3. A blue earbuds icon appears in the tray. Right-click it and turn on **Start with Windows**.

From then on, open the AirPods case near your PC. The battery card pops up and the AirPods connect.

**Tray icon:** left-click shows the battery card; right-click opens the menu (connect/disconnect, pick a device, toggle features).

## How it works

| Feature | Mechanism |
|---|---|
| Battery / case-open / in-ear | AirPods constantly broadcast a Bluetooth LE "proximity pairing" message (Apple manufacturer data `0x004C`, type `0x07`). PodBridge listens passively with the WinRT `BluetoothLEAdvertisementWatcher` and decodes it ([`src/proximity.h`](src/proximity.h)). Only cases close to the PC count (signal strength filter), so other people's AirPods are ignored. |
| Connect / disconnect | The same driver request the *Connect* button in Windows Sound settings sends: `KSPROPERTY_ONESHOT_RECONNECT` / `DISCONNECT` to the AirPods' Bluetooth audio drivers (A2DP + Hands-Free) ([`src/bt_audio.cpp`](src/bt_audio.cpp)). |
| Auto-pause | The Windows global media session API (`GlobalSystemMediaTransportControlsSessionManager`). It only pauses if something is actually playing, and only resumes what it paused. |

Settings are stored in `HKCU\Software\PodBridge`. Advanced: `RssiThreshold` (DWORD, default `-60`, read as a signed value). Raise it toward `-50` if your neighbour's AirPods trigger the popup; lower it toward `-70` if yours only trigger when very close.

## Limitations

Some Mac features depend on Apple-only technology and can't be replicated on Windows:

- **Automatic switching between your Apple devices** (iCloud-based).
- **Spatial audio / head tracking, Siri, and noise-control switching** need Apple's proprietary protocol.
- AirPods use **AAC/SBC** on Windows; call audio uses the Hands-Free profile, so quality drops while the mic is in use (true for every Bluetooth headset on Windows).
- Apple encrypts part of the broadcast with keys only your iCloud devices have, so PodBridge identifies *your* AirPods by proximity instead.
- Battery is reported in 10% steps (that's what the broadcast contains).

## Building from source

Requirements: Visual Studio 2022 (Desktop C++ workload, includes the Windows SDK) and CMake 3.20+.

```bash
cmake -S . -B build -A x64
```

```bash
cmake --build build --config Release
```

The exe is at `build/Release/PodBridge.exe`. Every push builds x64 and ARM64 on GitHub Actions; pushing a tag like `v1.0.0` publishes a release.

Parser unit tests (any OS):

```bash
g++ -std=c++17 -Isrc tests/test_proximity.cpp -o test_proximity && ./test_proximity
```

## Project layout

```
src/main.cpp         tray icon, menu, app logic (auto-connect, ear detection)
src/proximity.h      AirPods BLE advertisement parser (platform-independent)
src/ble_scanner.*    Bluetooth LE listener (WinRT)
src/bt_audio.*       paired devices + connect/disconnect
src/popup.*          battery card window
src/media.*          pause/resume media
src/settings.*       registry settings, start with Windows
```

## Disclaimer

Not affiliated with or endorsed by Apple Inc. AirPods is a trademark of Apple Inc. MIT licensed.
