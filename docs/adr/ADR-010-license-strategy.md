# ADR-010: License Strategy for HEVC Codec

## Status
Accepted

## Context
AGENTS.md declares ONC as proprietary (no GPL) and HEVC with patent pool.
The current implementation uses FFmpeg with libx265 (software HEVC encoder),
which is GPL-licensed when linked with libx265. This contradicts the "no GPL"
policy in AGENTS.md if the product is distributed.

## Decision
- Short-term: continue using libx265 for development/testing (internal use only).
- Before distribution: migrate HEVC encoding to NVENC (hevc_nvenc) via FFmpeg
  with LGPL build (no libx265). NVENC is hardware-accelerated and avoids GPL.
- Decoding: use D3D11VA/CUVID hardware decoders where available; fall back to
  software libavcodec (LGPL) for HEVC decoding.
- Audio: Opus via libopus (BSD, compatible with proprietary).
- Document the license of every third-party dependency in docs/DEPENDENCIES.md.

## Consequences
- NVENC requires NVIDIA GPU (GTX 1660 Super or newer). Non-NVIDIA systems
  fall back to software encoding (LGPL libavcodec, no B-frames, lower quality).
- FFmpeg must be built with --disable-gpl --enable-nvenc for distribution.
- Patent pool (HEVC) still requires licensing for commercial products.

## Related
- ON-NDI-Tools-equivalencia-v2.md section 3, item 7
- Roadmap stage 2 (Backend GPU)
