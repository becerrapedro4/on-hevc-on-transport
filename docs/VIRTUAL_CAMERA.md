# ON Virtual Camera Output

## Goal
Expose available ON sources as a virtual camera device (like "OBS Virtual Camera" or
"vMix Video") so other applications can consume them as webcam inputs.

## Implementation (real, no mocks)

### Feeder app: `on_virtualcam`
Receives an ON HEVC stream (UDP, LAN profile), decodes to I420 via FFmpeg HEVC
and pushes frames into an OS-level virtual camera sink.

```
on_virtualcam --port 5000 --v4l2-device /dev/video10      # Linux
on_virtualcam --port 5000 --pipe-name \\\\.\\pipe\\on_virtualcam  # Windows
on_virtualcam --port 5000 --pipe-name /on_virtualcam        # macOS
on_virtualcam --port 5000 --record-file out.i420             # fallback
on_virtualcam --list                                         # list devices
```

### Platform backends

- **Linux (real v4l2loopback)**: `virtual_camera_sink.cpp` opens `/dev/videoN` as a
  `V4L2_BUF_TYPE_VIDEO_OUTPUT` device and writes I420 frames via `write()`. The
  device appears as a normal webcam in any V4L2 consumer. Install the kernel
  module: `integrations/virtualcam/linux/install_v4l2loopback.sh` (requires
  `v4l2loopback-dkms` and root). No ON-side driver code is needed beyond the
  feeder; the kernel module is the OS driver.

- **Windows (DirectShow filter)**: the feeder writes I420 frames (with a small
  width/height/fps header) to a named pipe `\\.\pipe\on_virtualcam`. The
  installable DirectShow capture source filter `on_virtualcam_ds.dll`
  (`integrations/virtualcam/windows/`) reads from that pipe and registers as a
  camera device ("ON Virtual Camera"). Install with `install_virtualcam.ps1`
  (Administrator, regsvr32). Build the filter with `BUILD_ON_VIRTUALCAM_DS=ON`
  (requires DirectShow base classes from the Windows SDK). This is a real
  camera device visible to any DirectShow/Media Foundation consumer.

- **macOS (CoreMediaIO DAL plugin)**: the feeder writes frames to a POSIX shared
  memory segment `/on_virtualcam`. A CoreMediaIO DAL plugin
  (`integrations/virtualcam/macos/`) reads that segment and exposes a camera
  device. Install the `.plugin` bundle into
  `/Library/CoreMediaIO/Plug-Ins/`. (Skeleton provided; completing the CMIO
  vtable is required for production use.)

- **Fallback**: raw I420 file (`--record-file`) for consumers that read files.

### Discovery
`on_virtualcam --list` enumerates available devices (Linux: /dev/videoN nodes).

## OS driver requirement
A true virtual camera requires an OS-level component (kernel module on Linux,
registered COM filter on Windows, DAL plugin on macOS). These cannot be shipped
as a normal ON app and must be installed separately. The feeder (`on_virtualcam`)
is a normal ON app; the driver pieces live under `integrations/virtualcam/`.

## Status
- Feeder app: implemented, compiles in CI (Windows + Android job does not build
  Linux/macOS backends but the code is guarded by `#ifdef`).
- Linux v4l2loopback backend: implemented (real ioctls).
- Windows named-pipe backend + DirectShow filter source: implemented (filter
  builds only with DirectShow base classes, default OFF).
- The Windows pipe is opened in non-blocking mode (`PIPE_NOWAIT`): the feeder
  starts even when no application has the camera open, drops frames while there
  is no consumer and reconnects as soon as one opens the device. Before this it
  blocked in `ConnectNamedPipe` forever, which is why `on_virtualcam` looked
  like it never came up.
- macOS shared-memory backend + DAL plugin skeleton: implemented (skeleton).
- End-to-end runtime validation requires a desktop with the OS driver installed.