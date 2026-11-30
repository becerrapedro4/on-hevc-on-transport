package com.on.mobile

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioPlaybackCaptureConfiguration
import android.media.AudioRecord
import android.media.projection.MediaProjection
import android.os.SystemClock
import kotlin.math.max

/**
 * Captures the device's playback audio (apps that allow capture) through
 * AudioPlaybackCapture and encodes it to 20 ms Opus packets at 48 kHz stereo.
 */
class AudioCapture(
    private val projection: MediaProjection,
    private val onPacket: (packet: ByteArray, ptsMs: Long) -> Unit,
    private val onError: (String) -> Unit
) {
    private var record: AudioRecord? = null
    private var thread: Thread? = null
    private var encoderHandle = 0L
    @Volatile private var running = false

    fun start(): Boolean {
        val configuration = try {
            AudioPlaybackCaptureConfiguration.Builder(projection)
                .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                .addMatchingUsage(AudioAttributes.USAGE_GAME)
                .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN)
                .build()
        } catch (error: Exception) {
            onError("AudioPlaybackCapture no disponible: ${error.message}")
            return false
        }

        val audioFormat = AudioFormat.Builder()
            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
            .setSampleRate(OnAudioProfile.SAMPLE_RATE)
            .setChannelMask(AudioFormat.CHANNEL_IN_STEREO)
            .build()

        val frameBytes = OnAudioProfile.FRAME_SAMPLES * OnAudioProfile.CHANNELS * 2
        val minBuffer = AudioRecord.getMinBufferSize(
            OnAudioProfile.SAMPLE_RATE,
            AudioFormat.CHANNEL_IN_STEREO,
            AudioFormat.ENCODING_PCM_16BIT
        )

        val audioRecord = try {
            AudioRecord.Builder()
                .setAudioFormat(audioFormat)
                .setBufferSizeInBytes(max(minBuffer, frameBytes * 8))
                .setAudioPlaybackCaptureConfig(configuration)
                .build()
        } catch (error: Exception) {
            onError("No se pudo crear AudioRecord: ${error.message}")
            return false
        }

        if (audioRecord.state != AudioRecord.STATE_INITIALIZED) {
            onError("AudioRecord no inicializado (¿permiso RECORD_AUDIO?)")
            audioRecord.release()
            return false
        }

        encoderHandle = OpusCodec.newEncoder()
        if (encoderHandle == 0L) {
            onError("No se pudo crear el encoder Opus")
            audioRecord.release()
            return false
        }

        record = audioRecord
        audioRecord.startRecording()
        running = true

        thread = Thread({ captureLoop(audioRecord) }, "on-audio-capture").also {
            it.isDaemon = true
            it.start()
        }
        return true
    }

    private fun captureLoop(audioRecord: AudioRecord) {
        val frame = ShortArray(OnAudioProfile.FRAME_SAMPLES * OnAudioProfile.CHANNELS)
        var filled = 0
        while (running) {
            val read = try {
                audioRecord.read(frame, filled, frame.size - filled)
            } catch (_: Exception) {
                -1
            }
            if (read < 0) break
            if (read == 0) continue
            filled += read
            if (filled < frame.size) continue

            val packet = OpusCodec.nativeEncode(encoderHandle, frame, OnAudioProfile.FRAME_SAMPLES)
            if (packet != null) {
                onPacket(packet, SystemClock.elapsedRealtime())
            }
            filled = 0
        }
    }

    fun stop() {
        running = false
        try {
            record?.stop()
        } catch (_: Exception) {
        }
        try {
            record?.release()
        } catch (_: Exception) {
        }
        record = null
        thread?.join(500)
        thread = null
        if (encoderHandle != 0L) {
            OpusCodec.nativeDestroyEncoder(encoderHandle)
            encoderHandle = 0L
        }
    }
}
