# ADR-007: Virtual Camera Output via OS-Level Driver Bridge

## Status
Accepted

## Context
The ON suite needs to expose received sources as a virtual camera device so other
applications can consume them as webcam inputs. A true virtual camera requires an
OS-level driver (v4l2loopback on Linux, a registered DirectShow/Media Foundation
filter on Windows, a CoreMediaIO DAL plugin on macOS). These cannot be shipped as
a normal ON app binary.

## Decision
- Implement `on_virtualcam`, a normal ON app that receives an ON HEVC stream,
  decodes to I420 and feeds an OS-level virtual camera sink.
- Platform backends:
  - Linux: write I420 to a v4l2loopback device (real V4L2 ioctls).
  - Windows: write I420 to a named pipe consumed by an installable DirectShow
    capture filter (`on_virtualcam_ds.dll`).
  - macOS: write I420 to a POSIX shared memory segment consumed by a
    CoreMediaIO DAL plugin.
  - Fallback: raw I420 file.
- OS driver pieces live under `integrations/virtualcam/` and are installed
  separately (not part of the normal app build, except Linux which needs no
  custom driver beyond the kernel module).

## Consequences
- Feeder app compiles in the normal CI build (Windows + Android).
- Platform driver pieces require OS SDKs and separate installation.
- End-to-end validation requires a desktop with the OS driver installed.