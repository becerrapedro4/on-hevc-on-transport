package com.on.mobile

/** Video profiles requested for ON Mobile (same targets as the desktop apps). */
enum class OnProfile(
    val label: String,
    val width: Int,
    val height: Int,
    val fps: Int,
    val bitrate: Int
) {
    P720_30("720p30 - 4 Mbps", 1280, 720, 30, 4_000_000),
    P1080_30("1080p30 - 8 Mbps", 1920, 1080, 30, 8_000_000),
    P1080_60("1080p60 - 12 Mbps", 1920, 1080, 60, 12_000_000);

    override fun toString(): String = label

    companion object {
        fun fromIndex(index: Int): OnProfile = entries.getOrElse(index) { P1080_30 }
    }
}

/** Audio profile: Opus, 48 kHz, stereo, 20 ms frames. */
object OnAudioProfile {
    const val SAMPLE_RATE = 48_000
    const val CHANNELS = 2
    const val FRAME_SAMPLES = 960 // 20 ms
    const val BITRATE = 128_000
}
