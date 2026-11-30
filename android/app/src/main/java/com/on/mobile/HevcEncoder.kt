package com.on.mobile

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.view.Surface

/**
 * HEVC encoder fed through an input Surface (MediaProjection VirtualDisplay).
 * Output access units are normalized to Annex-B and carry VPS/SPS/PPS in-band
 * on every keyframe, so a receiver can join at any keyframe.
 */
class HevcEncoder(
    private val profile: OnProfile,
    private val onAccessUnit: (data: ByteArray, keyframe: Boolean, ptsMs: Long) -> Unit,
    private val onError: (String) -> Unit
) {
    companion object {
        const val MIME = "video/hevc"
    }

    private var codec: MediaCodec? = null
    private var handlerThread: HandlerThread? = null
    private var inputSurface: Surface? = null
    private var parameterSets: ByteArray? = null
    @Volatile private var running = false

    val surface: Surface? get() = inputSurface

    fun start(): Boolean {
        val format = MediaFormat.createVideoFormat(MIME, profile.width, profile.height).apply {
            setInteger(
                MediaFormat.KEY_COLOR_FORMAT,
                MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface
            )
            setInteger(MediaFormat.KEY_BIT_RATE, profile.bitrate)
            setInteger(MediaFormat.KEY_FRAME_RATE, profile.fps)
            // 1 second GOP keeps the receiver able to resync quickly after loss.
            setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
            try {
                setInteger(
                    MediaFormat.KEY_BITRATE_MODE,
                    MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR
                )
            } catch (_: Exception) {
            }
            // Keep producing frames when the captured screen does not change.
            try {
                setLong(MediaFormat.KEY_REPEAT_PREVIOUS_FRAME_AFTER, 100_000L)
            } catch (_: Exception) {
            }
            try {
                setInteger(MediaFormat.KEY_MAX_B_FRAMES, 0)
            } catch (_: Exception) {
            }
            try {
                setInteger(MediaFormat.KEY_PRIORITY, 0)
            } catch (_: Exception) {
            }
        }

        return try {
            val thread = HandlerThread("on-hevc-encoder").also { it.start() }
            handlerThread = thread
            val handler = Handler(thread.looper)
            val encoder = MediaCodec.createEncoderByType(MIME)
            encoder.setCallback(object : MediaCodec.Callback() {
                override fun onInputBufferAvailable(codec: MediaCodec, index: Int) {
                    // Surface input: the encoder owns its input buffers.
                }

                override fun onOutputBufferAvailable(
                    codec: MediaCodec,
                    index: Int,
                    info: MediaCodec.BufferInfo
                ) {
                    try {
                        val buffer = codec.getOutputBuffer(index)
                        if (buffer != null && info.size > 0) {
                            val data = ByteArray(info.size)
                            buffer.position(info.offset)
                            buffer.get(data)

                            if ((info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0) {
                                parameterSets = NalUnits.toAnnexB(data)
                            } else {
                                val keyframe =
                                    (info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0
                                var accessUnit = NalUnits.toAnnexB(data)
                                if (keyframe) {
                                    parameterSets?.let { accessUnit = it + accessUnit }
                                }
                                if (accessUnit.isNotEmpty()) {
                                    onAccessUnit(accessUnit, keyframe, info.presentationTimeUs / 1000)
                                }
                            }
                        }
                    } catch (error: Exception) {
                        onError("Salida del encoder HEVC: ${error.message}")
                    } finally {
                        try {
                            codec.releaseOutputBuffer(index, false)
                        } catch (_: Exception) {
                        }
                    }
                }

                override fun onOutputFormatChanged(codec: MediaCodec, format: MediaFormat) {
                    try {
                        val csd = format.getByteBuffer("csd-0")
                        if (csd != null) {
                            val bytes = ByteArray(csd.remaining())
                            csd.get(bytes)
                            parameterSets = NalUnits.toAnnexB(bytes)
                        }
                    } catch (_: Exception) {
                    }
                }

                override fun onError(codec: MediaCodec, error: MediaCodec.CodecException) {
                    onError("Encoder HEVC: ${error.diagnosticInfo ?: error.message}")
                }
            }, handler)

            encoder.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            inputSurface = encoder.createInputSurface()
            encoder.start()
            codec = encoder
            running = true
            true
        } catch (error: Exception) {
            onError("No se pudo crear el encoder HEVC: ${error.message}")
            release()
            false
        }
    }

    /** Forces an IDR (used when the link is (re)established). */
    fun requestKeyFrame() {
        val encoder = codec ?: return
        try {
            val params = Bundle()
            params.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0)
            encoder.setParameters(params)
        } catch (_: Exception) {
        }
    }

    fun release() {
        running = false
        try {
            codec?.stop()
        } catch (_: Exception) {
        }
        try {
            codec?.release()
        } catch (_: Exception) {
        }
        codec = null
        try {
            inputSurface?.release()
        } catch (_: Exception) {
        }
        inputSurface = null
        handlerThread?.quitSafely()
        handlerThread = null
        parameterSets = null
    }

    val isRunning: Boolean get() = running
}
