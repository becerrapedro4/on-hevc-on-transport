# ON Virtual Camera Output

## Goal
Expose available ON sources as a virtual camera device (like "OBS Virtual Camera" or "vMix Video") so other applications can consume them as webcam inputs.

## Limitation
A real virtual camera requires an OS-level driver:
- Windows: DirectShow / Media Foundation virtual camera (signed driver, COM registration).
- macOS: CoreMediaIO DAL plugin (signed, notarized).
- Linux: v4l2loopback kernel module + userspace feeder.

This repository does not ship OS drivers, and building one is outside the scope of the ON transport suite. Therefore a true virtual camera cannot be implemented as a normal ON app.

## Feasible bridge (recommended)
1. Run `on_viewer` or a new `on_virtualcam` feeder to receive an ON stream and decode to raw frames.
2. Feed those frames into an existing virtual camera framework:
   - OBS Studio Virtual Camera (via obs-websocket or a small plugin).
   - vMix (Video input from NDI/SRT/RTMP).
   - FFmpeg `v4l2loopback` / `gdigrab`-reverse pipelines.
   - A Python bridge using `pyvirtualcam` + `on_viewer --record` (I420) output.

## Proposed ON-side helper (future)
An `on_virtualcam` app could:
- Accept `--source <ip:port>` and `--device-name`.
- Decode HEVC and push I420 frames to a named pipe / shared memory segment.
- A separate, signed OS driver/plugin reads that segment and presents a camera device.

Until such a driver exists, use the bridge above.
