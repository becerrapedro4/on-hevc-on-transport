#pragma once

#include "on_codec.h"

// ============================================================================
// HEVC Codec Factory - returns encoder or decoder based on context
// ============================================================================

namespace ON::Codec::Hevc {

// Create HEVC encoder instance
std::unique_ptr<ICodec> createEncoder(const CodecConfig& config);

// Create HEVC decoder instance
std::unique_ptr<ICodec> createDecoder(const CodecConfig& config);

// Check if HEVC hardware encoding is available
bool hasHardwareEncoder();

// Check if HEVC hardware decoding is available
bool hasHardwareDecoder();

// Get preferred encoder type based on available hardware
CodecType getPreferredEncoder();

// Get preferred decoder type based on available hardware
CodecType getPreferredDecoder();

} // namespace ON::Codec::Hevc