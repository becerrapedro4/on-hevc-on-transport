# ON Audio Module
# PCM and Opus audio engine for professional audiovisual transport

cmake_minimum_required(VERSION 3.20)
set(ON_AUDIO ON)

add_library(on_audio STATIC
    audio_engine.cpp
    opus_encoder.c
    opus_decoder.c
    pcm_utils.c
)

target_include_directories(on_audio PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include/on>
)

target_sources(on_audio PUBLIC
    # audio_engine.cpp - main audio engine implementation
    # opus_encoder.c - Opus encoder (if using libopus)
    # opus_decoder.c - Opus decoder (if using libopus)
    # pcm_utils.c - PCM format utilities
)

# Version
target_compile_definitions(on_audio PRIVATE
    ON_AUDIO_MAJOR=0
    ON_AUDIO_MINOR=1
    ON_AUDIO_PATCH=0
)

# Audio feature flags
target_compile_definitions(on_audio PRIVATE
    ON_AUDIO_PCM=1           # PCM format support
    ON_AUDIO_OPUS=2          # Opus format support
    ON_AUDIO_48kHZ=3         # 48 kHz professional sample rate
    ON_AUDIO_MAX_CHANNELS=5  # max 32 audio channels (2^5=32, scalable)
    ON_AUDIO_TIMESTAMPS=4    # audio timestamp support
    ON_AUDIO_CLOCK_SYNC=5    # clock synchronization
    ON_AUDIO_DRIFT_CORRECT=6 # drift correction
    ON_AUDIO_AVSYNC=7        # audio/video synchronization
    ON_AUDIO_INDEPENDENT_STREAMS=8  # independent audio streams
    ON_AUDIO_Q32=32          # 32 channel support constant
)

# Install
install(TARGETS on_audio
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    PUBLIC_HEADER DESTINATION include/on)