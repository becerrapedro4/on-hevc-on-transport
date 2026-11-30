package com.on.mobile

import android.media.MediaCodec
import android.media.MediaFormat
import android.os.Handler
import android.os.HandlerThread
import android.os.SystemClock
import android.view.Surface
import java.nio.ByteBuffer

/**
 * HEVC decoder that consumes Annex-B access units reassembled from ON.
 * The parameter sets are taken from the first keyframe (the sender repeats
 * VPS/SPS/PPS on every IDR), which lets the decoder start at any join point.
 */
class HevcDecoder(
    private val surface: Surface,
    private val onError: (String) -> Unit,
    private val onFrameDecoded: (Long) -> Unit
) {
    companion object {
        const val MIME = "video/hevc"
    }

    private val lock = Any()
    private val queue = ArrayDeque<Pair<ByteArray, Long>>()
    private val availableInputs = ArrayDeque<Int>()

    private var codec: MediaCodec? = null
    private var handlerThread: HandlerThread? = null
    @Volatile private var configured = false
    @Volatile private var failed = false
    @Volatile private var running = false

    private var videoWidth = 1920
    private var videoHeight = 1080

    fun setVideoSize(width: Int, height: Int) {
        if (width > 0 && height > 0) {
            videoWidth = width
            videoHeight = height
        }
    }

    /** Called from the ON receive thread. */
    fun submit(accessUnit: ByteArray) {
        if (accessUnit.isEmpty() || failed) return
        if (!configured && !configure(accessUnit)) return
        synchronized(lock) {
            // Bounded queue: old frames are useless for live video.
            if (queue.size >= 12) queue.removeFirst()
            queue.addLast(accessUnit to SystemClock.elapsedRealtime())
        }
        pump()
    }

    private fun configure(accessUnit: ByteArray): Boolean {
        val parameterSets = NalUnits.parameterSets(accessUnit)
        if (parameterSets == null) return false

        return try {
            val thread = HandlerThread("on-hevc-decoder").also { it.start() }
            handlerThread = thread
            val handler = Handler(thread.looper)
            val decoder = MediaCodec.createDecoderByType(MIME)
            decoder.setCallback(object : MediaCodec.Callback() {
                override fun onInputBufferAvailable(codec: MediaCodec, index: Int) {
                    synchronized(lock) { availableInputs.addLast(index) }
                    pump()
                }

                override fun onOutputBufferAvailable(
                    codec: MediaCodec,
                    index: Int,
                    info: MediaCodec.BufferInfo
                ) {
                    try {
                        codec.releaseOutputBuffer(index, true)
                        if (info.size > 0) onFrameDecoded(info.presentationTimeUs / 1000)
                    } catch (_: Exception) {
                    }
                }

                override fun onOutputFormatChanged(codec: MediaCodec, format: MediaFormat) {
                    val width = format.getInteger(MediaFormat.KEY_WIDTH, videoWidth)
                    val height = format.getInteger(MediaFormat.KEY_HEIGHT, videoHeight)
                    if (width > 0 && height > 0) {
                        videoWidth = width
                        videoHeight = height
                    }
                }

                override fun onError(codec: MediaCodec, error: MediaCodec.CodecException) {
                    onError("Decoder HEVC: ${error.diagnosticInfo ?: error.message}")
                }
            }, handler)

            val format = MediaFormat.createVideoFormat(MIME, videoWidth, videoHeight).apply {
                setByteBuffer("csd-0", ByteBuffer.wrap(parameterSets))
            }
            decoder.configure(format, surface, null, 0)
            decoder.start()
            codec = decoder
            configured = true
            running = true
            true
        } catch (error: Exception) {
            failed = true
            onError("No se pudo iniciar el decoder HEVC: ${error.message}")
            false
        }
    }

    private fun pump() {
        val decoder = codec ?: return
        while (true) {
            val next = synchronized(lock) {
                if (queue.isEmpty() || availableInputs.isEmpty()) {
                    null
                } else {
                    availableInputs.removeFirst() to queue.removeFirst()
                }
            } ?: return

            val index = next.first
            val frame = next.second.first
            val ptsMs = next.second.second

            try {
                val buffer = decoder.getInputBuffer(index)
                if (buffer == null || frame.size > buffer.capacity()) {
                    decoder.queueInputBuffer(index, 0, 0, ptsMs * 1000, 0)
                    continue
                }
                buffer.clear()
                buffer.put(frame)
                decoder.queueInputBuffer(index, 0, frame.size, ptsMs * 1000, 0)
            } catch (_: Exception) {
            }
        }
    }

    fun release() {
        running = false
        configured = false
        try {
            codec?.stop()
        } catch (_: Exception) {
        }
        try {
            codec?.release()
        } catch (_: Exception) {
        }
        codec = null
        handlerThread?.quitSafely()
        handlerThread = null
        synchronized(lock) {
            queue.clear()
            availableInputs.clear()
        }
    }

    val isRunning: Boolean get() = running
}
