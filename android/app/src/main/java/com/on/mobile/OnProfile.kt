package com.on.mobile

/** Video profiles requested for ON Mobile (same targets as the desktop apps).
 * Bitrates now include headroom for Opus 48 kHz stereo audio (~128 kbps).
 */
enum class OnProfile(
    val label: String,
    val width: Int,
    val height: Int,
    val fps: Int,
    val bitrate: Int
) {
    P720_30("720p30 - 5 Mbps (with audio)", 1280, 720, 30, 5_000_000),
    P1080_30("1080p30 - 9 Mbps (with audio)", 1920, 1080, 30, 9_000_000),
    P1080_60("1080p60 - 13 Mbps (with audio)", 1920, 1080, 60, 13_000_000);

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