#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>
#include <algorithm>

namespace ON::Audio {

// PCM format enumeration
enum class PcmFormat {
    I16Monophonic,   // 16-bit PCM, mono
    I16Stereo,       // 16-bit PCM, stereo
    F32Mono,         // 32-bit float PCM, mono
    F32Stereo        // 32-bit float PCM, stereo
};

// Convert interleaved float PCM to interleaved int16 PCM
// Input: float samples in range [-1.0, 1.0], output: 16-bit samples in range [-32768, 32767]
void float_to_int16(const float* input, size_t num_samples, int16_t* output) {
    for (size_t i = 0; i < num_samples; ++i) {
        float s = input[i];
        // Clamp to valid range
        if (s > 1.0f) s = 1.0f;
        if (s < -1.0f) s = -1.0f;
        output[i] = static_cast<int16_t>(s * 32767.0f);
    }
}

// Convert interleaved int16 PCM to interleaved float PCM
// Input: 16-bit samples in range [-32768, 32767], output: float samples in range [-1.0, 1.0]
void int16_to_float(const int16_t* input, size_t num_samples, float* output) {
    for (size_t i = 0; i < num_samples; ++i) {
        output[i] = static_cast<float>(input[i]) / 32767.0f;
    }
}

// Write WAV header for the given format
struct WavHeader {
    char chunk_id[4] = {'R', 'I', 'F', 'F'};
    int32_t chunk_size = 0;          // File size - 8
    char format[4] = {'W', 'A', 'V', 'E'};
    char subchunk1_id[4] = {'f', 'm', 't', ' '};
    int32_t subchunk1_size = 16;
    int16_t audio_format = 1;        // 1 = PCM
    int16_t num_channels = 1;
    int32_t sample_rate = 48000;
    int32_t byte_rate = 0;           // sample_rate * num_channels * bits_per_sample / 8
    int16_t block_align = 0;
    int16_t bits_per_sample = 16;
    char subchunk2_id[4] = {'d', 'a', 't', 'a'};
    int32_t subchunk2_size = 0;      // Data size
};

// Create a WAV file from interleaved PCM data
bool write_wav(const char* filename, const int16_t* pcm_data, size_t num_samples,
               int16_t num_channels, int32_t sample_rate) {
    WavHeader header;
    header.num_channels = num_channels;
    header.sample_rate = sample_rate;
    header.byte_rate = sample_rate * num_channels * (bits_per_sample / 8);
    header.block_align = num_channels * (bits_per_sample / 8);
    header.subchunk2_size = static_cast<int32_t>(num_samples * num_channels * sizeof(int16_t));
    header.chunk_size = 36 + header.subchunk2_size;

    FILE* f = fopen(filename, "wb");
    if (!f) {
        std::cerr << "[PCM] Could not open file for writing: " << filename << "\n";
        return false;
    }

    // Write header
    fwrite(&header, sizeof(header), 1, f);

    // Write audio data
    size_t data_size = static_cast<size_t>(num_samples) * num_channels * sizeof(int16_t);
    fwrite(pcm_data, sizeof(int16_t), data_size / sizeof(int16_t), f);

    fclose(f);
    return true;
}

// Read WAV file and return PCM data
bool read_wav(const char* filename, std::vector<int16_t>& pcm_data, int16_t& num_channels,
              int32_t& sample_rate) {
    FILE* f = fopen(filename, "rb");
    if (!f) {
        std::cerr << "[PCM] Could not open file for reading: " << filename << "\n";
        return false;
    }

    WavHeader header;
    if (fread(&header, sizeof(header), 1, f) != 1) {
        fclose(f);
        return false;
    }

    // Validate format
    if (header.audio_format != 1 || header.bits_per_sample != 16) {
        fclose(f);
        return false;  // Only support PCM 16-bit
    }

    num_channels = header.num_channels;
    sample_rate = header.sample_rate;

    size_t data_size = static_cast<size_t>(header.subchunk2_size) / (num_channels * sizeof(int16_t));
    pcm_data.resize(data_size * num_channels);

    if (fread(pcm_data.data(), sizeof(int16_t), data_size * num_channels, f) != data_size * num_channels) {
        fclose(f);
        return false;
    }

    fclose(f);
    return true;
}

// Calculate byte rate from format parameters
int32_t calculate_byte_rate(int32_t sample_rate, int16_t num_channels, int16_t bits_per_sample) {
    return sample_rate * num_channels * (bits_per_sample / 8);
}

// Calculate block align from format parameters
int16_t calculate_block_align(int16_t num_channels, int16_t bits_per_sample) {
    return num_channels * (bits_per_sample / 8);
}

}  // namespace ON::Audio