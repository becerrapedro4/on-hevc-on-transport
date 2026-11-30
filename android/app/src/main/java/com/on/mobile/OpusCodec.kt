package com.on.mobile

/** JNI facade over the vendored libopus (see src/main/cpp/opus_jni.cpp). */
object OpusCodec {

    init {
        System.loadLibrary("onopus")
    }

    external fun nativeVersion(): String

    external fun nativeCreateEncoder(sampleRate: Int, channels: Int, bitrate: Int): Long

    external fun nativeCreateDecoder(sampleRate: Int, channels: Int): Long

    external fun nativeEncode(handle: Long, pcm: ShortArray, frameSize: Int): ByteArray?

    external fun nativeDecode(handle: Long, packet: ByteArray, outPcm: ShortArray): Int

    external fun nativeDestroyEncoder(handle: Long)

    external fun nativeDestroyDecoder(handle: Long)

    fun newEncoder(): Long = nativeCreateEncoder(
        OnAudioProfile.SAMPLE_RATE,
        OnAudioProfile.CHANNELS,
        OnAudioProfile.BITRATE
    )

    fun newDecoder(): Long = nativeCreateDecoder(
        OnAudioProfile.SAMPLE_RATE,
        OnAudioProfile.CHANNELS
    )
}
