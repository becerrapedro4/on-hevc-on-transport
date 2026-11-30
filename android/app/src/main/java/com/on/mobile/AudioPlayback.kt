package com.on.mobile

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import kotlin.math.max

/** Decodes Opus packets with libopus and plays them through AudioTrack. */
class AudioPlayback(private val onError: (String) -> Unit) {

    private val queue = LinkedBlockingQueue<ByteArray>(60)
    private var track: AudioTrack? = null
    private var decoderHandle = 0L
    private var thread: Thread? = null
    @Volatile private var running = false

    fun start(): Boolean {
        val frameBytes = OnAudioProfile.FRAME_SAMPLES * OnAudioProfile.CHANNELS * 2
        val minBuffer = AudioTrack.getMinBufferSize(
            OnAudioProfile.SAMPLE_RATE,
            AudioFormat.CHANNEL_OUT_STEREO,
            AudioFormat.ENCODING_PCM_16BIT
        )

        val audioTrack = try {
            AudioTrack.Builder()
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE)
                        .build()
                )
                .setAudioFormat(
                    AudioFormat.Builder()
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .setSampleRate(OnAudioProfile.SAMPLE_RATE)
                        .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                        .build()
                )
                .setBufferSizeInBytes(max(minBuffer, frameBytes * 8))
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build()
        } catch (error: Exception) {
            onError("No se pudo crear AudioTrack: ${error.message}")
            return false
        }

        if (audioTrack.state != AudioTrack.STATE_INITIALIZED) {
            onError("AudioTrack no inicializado")
            audioTrack.release()
            return false
        }

        decoderHandle = OpusCodec.newDecoder()
        if (decoderHandle == 0L) {
            onError("No se pudo crear el decoder Opus")
            audioTrack.release()
            return false
        }

        track = audioTrack
        audioTrack.play()
        running = true
        thread = Thread({ playbackLoop(audioTrack) }, "on-audio-playback").also {
            it.isDaemon = true
            it.start()
        }
        return true
    }

    /** Called from the ON receive thread; never blocks. */
    fun submit(packet: ByteArray) {
        if (!running) return
        if (!queue.offer(packet)) {
            queue.poll()
            queue.offer(packet)
        }
    }

    private fun playbackLoop(audioTrack: AudioTrack) {
        val pcm = ShortArray(OnAudioProfile.FRAME_SAMPLES * OnAudioProfile.CHANNELS)
        while (running) {
            val packet = try {
                queue.poll(200, TimeUnit.MILLISECONDS)
            } catch (_: InterruptedException) {
                break
            } ?: continue

            val decoded = OpusCodec.nativeDecode(decoderHandle, packet, pcm)
            if (decoded <= 0) continue
            val samples = decoded * OnAudioProfile.CHANNELS
            try {
                audioTrack.write(pcm, 0, samples)
            } catch (_: Exception) {
                break
            }
        }
    }

    fun stop() {
        running = false
        thread?.join(500)
        thread = null
        try {
            track?.pause()
            track?.flush()
            track?.stop()
        } catch (_: Exception) {
        }
        try {
            track?.release()
        } catch (_: Exception) {
        }
        track = null
        if (decoderHandle != 0L) {
            OpusCodec.nativeDestroyDecoder(decoderHandle)
            decoderHandle = 0L
        }
        queue.clear()
    }
}
