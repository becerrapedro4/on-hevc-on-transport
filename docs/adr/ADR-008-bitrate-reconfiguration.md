# ADR-008: Bitrate-based encoder reconfiguration in Fase 1B

- **Status**: Accepted
- **Date**: 2026-12-03

## Context

Fase 1B needs congestion control with adaptive bitrate. The HEVC encoder is created
once via FFmpeg's libx265 wrapper (`ON::Codec::Hevc::createEncoder`). We considered
two adaptation mechanisms:

1. **Encoder recreation**: build a new `CodecConfig` with a new `bitrate_target` and
   call `createEncoder` again, replacing the `unique_ptr<ICodec>`.
2. **Runtime QP adjustment**: change QP per frame without reopening the encoder.

The earlier implementation was documented as "QP-based", but the `CodecConfig::qp`
field is not applied by the libx265 encoder path, so the effective change was always
the bitrate. The naming was corrected to **bitrate-based reconfiguration**.

## Decision

Use **encoder recreation, gated by a 15% target-change threshold**, driven by the
AIMD target bitrate. Runtime QP adjustment is not used.

## Rationale

- The FFmpeg libx265 wrapper does not expose `x265_encoder_reconfig`; `avcodec_open2`
  is the only initialization path, and changing `bit_rate`/`qp` on `AVCodecContext`
  after open has no effect in this FFmpeg version.
- Per-frame QP via `AVFrame::quality` is not reliably honoured by the installed
  FFmpeg/libx265 build (unverified on this platform), so relying on it would be
  untested.
- Recreation is infrequent (only when AIMD moves the target >15%), so the keyframe
  cost is amortized. The threshold prevents flapping.

## Consequences

- Adaptation is coarse and has a latency/quality spike on each reconfigure.
- A cheaper runtime path would require either (a) linking x265 directly and calling
  `x265_encoder_reconfig`, or (b) verifying `frame->quality` support on the CI
  toolchain. Both are tracked as follow-ups; neither blocks Fase 1B.
- `SenderOptions::congestion_enabled` (and `--no-cc`) allow disabling adaptation.
