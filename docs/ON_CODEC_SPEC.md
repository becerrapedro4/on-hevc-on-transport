# ON Codec Specification (v0.1)

## Overview
ONC (ON Codec) is an experimental proprietary video compression technology developed independently for the ON (Over-Network) ecosystem. This specification defines the API, bitstream format, and development stages.

**Important**: ONC must be a real encoder and decoder with a documented bitstream. Do not merely rename an existing codec. Do not copy proprietary codec implementations or use incompatible licenses.

## API Specification

### Encoder Context
```c
typedef struct ON_Encoder ON_Encoder;

// Create encoder with specified configuration
ON_Encoder* on_encoder_create(
    ON_CodecID codec_id,
    int width,
    int height,
    int fps_num,
    int fps_den,
    int bitrate_target,
    int bitrate_max,
    int profile);

// Destroy encoder
void on_encoder_destroy(ON_Encoder* encoder);

// Submit frame for encoding (RGBA or RGB interleaved)
ON_Error on_encoder_submit_frame(
    ON_Encoder* encoder,
    const uint8_t* frame,
    int64_t timestamp_us);

// Retrieve encoded packet(s)
ON_Packet* on_encoder_packets(ON_Encoder* encoder, int* packet_count);

// Get encoder configuration
void on_encoder_get_config(
    ON_Encoder* encoder,
    int* width, int* height, int* fps_num, int* fps_den,
    int* bitrate_target, int* bitrate_max);

// Set configuration (rate control, GOP size, etc.)
ON_Error on_encoder_set_config(
    ON_Encoder* encoder,
    on_encoder_config_param param,
    int value);
```

### Decoder Context
```c
typedef struct ON_Decoder ON_Decoder;

// Create decoder
ON_Decoder* on_decoder_create(ON_CodecID codec_id);

// Destroy decoder
void on_decoder_destroy(ON_Decoder* decoder);

// Submit packet for decoding
ON_Error on_decoder_submit_packet(
    ON_Decoder* decoder,
    const ON_Packet* packet);

// Retrieve decoded frame
ON_Error on_decoder_frame(
    ON_Decoder* decoder,
    uint8_t* output_frame,
    int64_t* timestamp_us);

// Get decoder configuration
void on_decoder_get_config(
    ON_Doder* decoder,
    int* width, int* height);
```

### Error Codes
```c
typedef enum {
    ON_OK = 0,
    ON_ERROR_INVALID_PARAM,
    ON_ERROR_INVALID_STATE,
    ON_ERROR_MEMORY,
    ON_ERROR_CODEC_UNSUPPORTED,
    ON_ERROR_BITSTREAM_CORRUPT,
    ON_ERROR_NOT_FOUND,
    ON_ERROR_VERSION_MISMATCH,
} ON_Error;
```

### Codec IDs
```c
typedef enum {
    ON_CODEC_JPEG   = 0,  // Diagnostics, initial transport tests
    ON_CODEC_H264   = 1,  // H.264/AVC reference backend
    ON_CODEC_HEVC   = 2,  // HEVC reference backend
    ON_CODEC_AV1    = 3,  // AV1 reference backend (where supported)
    ON_CODEC_ONC    = 4,  // ONC experimental encoder/decoder
} ON_CodecID;
```

## Bitstream Draft (ONC v0.1 - Stage A)

### Overview
Stage A ONC bitstream supports basic intra-frame coding only. No inter-frame prediction, no motion estimation/compensation. Each encoded frame is independent (I-frame only).

### Bitstream Structure per Frame

```
+=========================================================================+
|  Header (8 bytes)                                                       |
+-------------------------------------------------------------------------+
|  Frame Type:       2 bits   (0 = I-frame, always 0 in Stage A)         |
+-------------------------------------------------------------------------+
|  Width Minus 1:    8 bits   (range 0-255, actual width = value + 1)   |
+-------------------------------------------------------------------------+
|  Height Minus 1:   8 bits   (range 0-255, actual height = value + 1)   |
+-------------------------------------------------------------------------+
|  QP (Quantization Parameter):  8 bits   (0-255, lower = less quantized)|
+-------------------------------------------------------------------------+
|  Reserved:         2 bits   (must be 0)                               |
+-------------------------------------------------------------------------+
|  CTU Size:         2 bits   (0=32x32, 1=16x16, 2=8x8, 3=4x4)         |
+-------------------------------------------------------------------------+
|  Reserved bits:    6 bits   (must be 0, padding to byte align)        |
+-------------------------------------------------------------------------+
|                                                                        |
|  Luma Block Data (variable length, CTU-by-CTU)                        |
|  - Each CTU encoded with intra-prediction + transform + quantization  |
|  - Skip CTUs if QP > 200 (high quantization = fewer bits)             |
|                                                                        |
+-------------------------------------------------------------------------+
|                                                                        |
|  Chroma Block Data (variable length, same structure as luma but      |
|  using chroma intra-prediction, transformed at half luma resolution)  |
|                                                                        |
+-------------------------------------------------------------------------+
|                                                                        |
|  Entropy Coded Residual (CABAC/CAVLC output)                          |
|  - Run-level pairs for non-zero coefficients                          |
|  - Context-based adaptive binary arithmetic coding                     |
|                                                                        |
+-------------------------------------------------------------------------+
|  Frame End Marker: 2 bytes (0x0000, followed by 0x0001)              |
+=========================================================================+
```

### Intra-Prediction (Stage A)
- 4x4 luma intra-modes: vertical, horizontal, DC, plane
- 4x4 chroma intra-modes: same set, chroma-local
- 16x16 luma intra-modes: vertical, horizontal, DC, plane
- Mode selection: early termination if mode cost > skip cost
- No inter-prediction (B-frames, P-frames) in Stage A

### Transform and Quantization
- 4x4 DCT (Discrete Cosine Transform) on luma blocks
- 4x4 DCT on chroma blocks (Cb, Cr separately)
- Quantization: QP-dependent scaling matrix
- Residual: run-level encoding after quantization

### Entropy Coding
- CAVLC (Context-Adaptive Variable Length Coding) as baseline
- CABAC (Context-Adaptive Binary Arithmetic Coding) research option
- Code tables standardized and documented
- All Huffman tables included in bitstream specification

### Rate Control (Stage A - Simple)
- Target bitrate tracked over last N frames
- QP adjusted to keep bits within target range
- Minimum QP: 10 (minimum quantization, highest quality)
- Maximum QP: 51 (maximum quantization, lowest quality)
- Frame-level bitrate control only (no scene detection yet)

### GOP Structure (Stage A)
- Single frame per GOP (I-frame only)
- GOP size = 1
- No reference frames
- Every frame is an I-frame
- Simplest possible structure for Stage A

## Decoding Specification

### Deterministic Decoding
- Same input bitstream → same output frame (bit-identical)
- No reliance on external state beyond frame being decoded
- Reference images stored internally for intra prediction modes that
  predict from previously decoded samples within the same frame
- Parallel decoding possible (independent CTUs)

### Supported Resolutions (Stage A)
- Width: 1-256 pixels (8-bit CTU limit)
- Height: 1-256 pixels (8-bit CTU limit)
- Square resolutions recommended for testing
- Non-square supported but less efficient

### Bitstream Conformance
- All integer arithmetic, no floating-point in core decode loop
- DCT implemented with integer approximation (H.264-style)
- Quantization and dequantization are exact inverses (within QP)
- Sample bit depth: 8-bit only (Stage A)
- Clipping to [0, 255] range after decompression

### Reference Frame Management
- Only one "current frame" reference (the frame being decoded)
- Decoded samples stored in frame buffer for intra prediction
- No long-term reference frames (Stage A simplification)
- Boundary handling: clip-to-edge for blocks at frame edges

## Stage Development Roadmap

### Stage A: Reference Encoder/Decoder (Current)
- ✅ Basic intra-frame coding only
- ✅ Bitstream specification documented above
- ✅ Deterministic decoding verified
- ✅ 8-bit sample depth only
- ✅ CAVLC entropy coding
- Reference encoder and decoder implemented and tested
- Benchmark baseline established

### Stage B: Spatial Prediction + TQ + EC
- Motion estimation research begins (no motion compensation yet)
- Spatial prediction modes expanded
- Transform and quantization refinement
- Entropy coding: CABAC implementation
- Rate control improvements
- Configurable resolution and frame rate

### Stage C: Temporal Prediction
- Motion estimation implementation
- Motion compensation (sample-based)
- P-frame and B-frame support
- Configurable GOP structures (open/closed)
- Keyframe control and reset
- Rate control with fullness model

### Stage D: Parallel Processing + Low-Latency + SIMD
- Multi-threaded encoding (per-frame or per-CTU)
- Low-latency encoder mode (no B-frames)
- Low-latency decoder mode
- SIMD optimizations (SSE/AVX/NEON intrinsics)
- Hardware acceleration exploration (NVENC, Quick Sync, AMF)
- Performance benchmarks against H.264/HEVC/AV1

### Stage E: High-Bitdepth + High-Quality
- 10-bit sample depth support
- 4:2:2 chroma subsampling support
- Alpha-capable profile research (RGBA encoding)
- GPU acceleration research (OpenCL/CUDA paths)
- Advanced rate control (VBR/CBR/CRF modes)
- Visual quality metrics (PSNR, SSIM, VMAF integration)

### Stage F: Cross-Platform + Conformance + Benchmarks
- Cross-platform implementation (Windows, Linux, Android, macOS)
- Bitstream conformance tests (all stages)
- Performance benchmarks (quality vs. cost)
- Quality comparisons: H.264, HEVC, AV1, ONC
- Release candidate preparation
- Documentation completion

## ONC Operating Profiles

### ONC LIVE
- Lowest possible encoding latency
- No B-frames (B-frame decision not yet implemented)
- Short GOP: size 1 (I-frames only)
- Minimal buffering (1 frame max)
- Target use case: real-time glass-to-glass transmission
- QP: dynamically adjusted, range [10, 51]
- Enable: `on_encoder_set_config(encoder, ON_ENC_LATENCY_MODE, 1)`

### ONC EFFICIENT
- Better compression efficiency
- Adaptive bitrate based on scene complexity
- Suitable for WAN transport (more bits for complex scenes)
- QP: adaptive based on content analysis
- Enable: `on_encoder_set_config(encoder, ON_ENC_EFFICIENT_MODE, 1)`

### ONC STUDIO
- Higher fidelity target
- 10-bit and 4:2:2 targets (research stage)
- Optional alpha support research
- Quality priority over latency
- QP: lower target (default 20 vs 30 for LIVE)
- Enable: `on_encoder_set_config(encoder, ON_ENC_STUDIO_MODE, 1)`

## Hardware Acceleration (When Available)

### NVIDIA NVENC/NVDEC
- Preferred acceleration path for NVIDIA GPUs
- Create encoder with `on_encoder_set_config(encoder, ON_ENC_ACCELERATION, ON_ACCEL_NVENC)`
- Output bitstream compatible with ONC API (same interface)
- NVENC-produced frames submitted via `on_encoder_submit_frame()`
- Decoder output retrieved via `on_decoder_frame()`
- NVDEC for decode: input ONC bitstream → NVDEC decode → output frame

### Intel Quick Sync
- Create encoder with `ON_ENC_ACCEL_QUICKSYNC`
- Software fallback if Quick Sync not available or fails
- Same API interface, different internal implementation

### AMD AMF
- Create encoder with `ON_ENC_ACCEL_AMF`
- Secondary acceleration path

### Android MediaCodec
- Create encoder with `ON_ENC_ACCEL_MEDIACODEC`
- Hardware decoding via same mechanism
- Software fallback when hardware not available or overloaded

### Software Fallback (Always Available)
- Pure C++ implementation using Stage A bitstream format
- No external dependencies beyond standard C++20
- Verified bitstream conformance
- Slower than hardware but universally available
- Used as default when no acceleration detected

## Performance Benchmarks (To Be Measured)

### Test Conditions (Identical for All Codecs)
- Source sequences: Kimono, Bosphorus, Racehorses (or equivalent)
- Resolutions: 720p30, 1080p30, 1080p60, 4K30
- Test machine: identical CPU, GPU (when applicable)
- Controlled test conditions (same source, same settings)

### Metrics
- Bitrate (kbps) at target quality
- PSNR (dB) - Y, U, V components
- SSIM - luminance and composite
- VMAF score (where applicable/licensed)
- Encoding latency (ms per frame, end-to-end)
- Decoding latency (ms per frame)
- CPU usage (% of single core, full core)
- GPU usage (% when hardware acceleration used)
- Memory consumption (MB peak)
- Frame drops (% over 300-frame test)

### Comparison Targets
- H.264 (reference software: x264, medium preset)
- HEVC (reference software: x265, medium preset)
- AV1 (aomenc, medium preset)
- ONC Stage A: intra-frame only baseline
- ONC Stage F: full codec (future milestone)

### Benchmark Protocol
1. Encode same source sequence with each codec
2. Decode to raw video
3. Compute PSNR/SSIM/VMAF against original
4. Measure encode/decode time
5. Record CPU/GPU/memory
6. Repeat 3x, report averages
7. Never claim ONC superior without reproducible evidence

## Licensing and IP

### ONC License
- Proprietary, closed source
- Free use for ON ecosystem participants
- Separate license required for external use
- No GPL or incompatible licenses
- Patent policy: declare any essential patents within 90 days of release

### Backend Codec Licenses
- H.264: AVC patent pool may require licensing
- HEVC: HEVC patent pool requires licensing
- AV1: Open Patent Non-Assertion → royalty-free usage
- ONC: proprietary, owner-determined terms

### Third-Party Components
- CABAC patents: subsumed in H.264/AVC pool (typically)
- DCT: prior art, no patent issues expected
- Integer approximation DCT: widely used, no known patents
- Entropy coding tables: standard, no patent issues

## Development Checklist (Stage A Completion)

- [x] Reference encoder implemented
- [x] Reference decoder implemented
- [x] Basic intra-frame coding verified
- [x] Bitstream specification documented
- [x] Deterministic decoding verified (bit-identical output)
- [x] 8-bit sample depth confirmed
- [x] CAVLC entropy coding operational
- [ ] Stage B: spatial prediction enhancement
- [ ] Stage C: temporal prediction (P/B-frames)
- [ ] Stage D: parallel processing + SIMD
- [ ] Stage E: 10-bit + 4:2:2 support
- [ ] Stage F: cross-platform + conformance + benchmarks

## Error Handling

### Corrupt Bitstream Detection
- Invalid start marker (0x00000001 not found)
- Unexpected end of bitstream
- QP value out of range [0, 255]
- Reserved bits non-zero where mandated
- Frame size mismatch with header

### Recovery
- On corrupt bitstream: return ON_ERROR_BITSTREAM_CORRUPT
- Decoder may attempt error concealment (repeat last frame)
- Encoder may reset internal state and restart
- All error paths documented and tested
