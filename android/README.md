# ON Mobile (Android)

Sender/receiver for the ON low-latency transport: screen + system audio over
Wi-Fi using HEVC (MediaCodec) and Opus (libopus via JNI).

## Requirements

- Android Studio Hedgehog (2023.1.1) or newer, or a local JDK 17 + Android SDK.
- SDK Platform 34, Build-Tools 34.0.0, NDK r26 (26.1.10909125), CMake 3.22.
- A device with Android 10 (API 29) or newer. HEVC encode/decode depends on the
  device SoC; the app reports a clear error when the codec is missing.

## Build

From Android Studio: **Open** the `android/` folder and press *Run*.

From the command line:

```bash
cd android
./gradlew assembleDebug
# APK: app/build/outputs/apk/debug/app-debug.apk
```

Android Studio writes `local.properties` with the SDK path; do not commit it.

## How it works

```
Sender                                    Receiver
MediaProjection -> VirtualDisplay         UDP :5000 (ON v1)
        |                                      |
   MediaCodec HEVC (Surface)  --ON DATA-->  HEVC reassembly -> MediaCodec -> SurfaceView
   AudioPlaybackCapture       --ON DATA-->  Opus (libopus JNI) -> AudioTrack
```

- ON wire format is byte-compatible with `core/include/on_udp.h` in the main
  repository (18-byte header, 10-byte fragment header, 1180-byte chunks).
- Video uses stream id 1, audio stream id 2. Audio packets are marked as
  keyframes because every Opus packet is independently decodable.
- `SESSION_INIT` (type `0x0004`) carries width/height/fps/audio format so the
  receiver can configure its decoder; the sender repeats it once per second.
- Heartbeats (`0x0007`) run every 500 ms in both directions for RTT/diagnostics.
- The sender prepends VPS/SPS/PPS to every keyframe, so a receiver can join at
  any IDR without an out-of-band handshake.

Audio: Opus 48 kHz stereo, 20 ms frames, 128 kbps. `AudioPlaybackCapture`
only captures apps that permit capture, so DRM/protected content stays silent
and the sender gracefully falls back to video-only.

## Interoperability

The Android receiver accepts the desktop `on_hevc_receiver`/`on_hevc_sender`
streams and vice versa (same ON v1 framing). The desktop receiver ignores
stream id 2 by default (`--stream-id 1`); pass `--stream-id 0` to accept any
stream, and audio packets are simply counted as video/data by that tool.

## Build status

Built and tested in this workspace with JDK 17, AGP 8.5.2, Gradle 8.7,
compileSdk 34, NDK 26.1.10909125 and CMake 3.22.1:

- `./gradlew testDebugUnitTest` passes (6 tests pinning the ON wire layout and
  fragment/session framing).
- `./gradlew assembleDebug` produces `app/build/outputs/apk/debug/app-debug.apk`
  (4.6 MB) with `libonopus.so` for arm64-v8a, armeabi-v7a and x86_64; the JNI
  entry points are exported.

Not exercised: MediaProjection, AudioPlaybackCapture and hardware HEVC/MediaCodec
need a physical Android 10+ device. Those paths are implemented but unverified
on device, and Latin American HEVC encoder availability varies per SoC.
