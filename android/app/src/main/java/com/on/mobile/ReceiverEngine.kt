package com.on.mobile

import android.view.Surface

/** Receiver pipeline: ON -> HEVC decoder (Surface) + Opus -> AudioTrack. */
class ReceiverEngine(
    private val port: Int,
    private val surface: Surface,
    private val onStatus: (String) -> Unit
) {
    private var transport: OnReceiver? = null
    private var decoder: HevcDecoder? = null
    private var playback: AudioPlayback? = null

    fun start(): Boolean {
        val hevc = HevcDecoder(
            surface,
            { message -> onStatus("ERROR $message") },
            { }
        )
        decoder = hevc

        val audio = AudioPlayback { message -> onStatus("Aviso audio: $message") }
        playback = if (audio.start()) audio else null

        val receiver = OnReceiver(
            port,
            onVideo = { accessUnit -> hevc.submit(accessUnit) },
            onAudio = { packet -> playback?.submit(packet) },
            onSession = { info ->
                hevc.setVideoSize(info.width, info.height)
                onStatus(
                    "Sesión ON ${info.width}x${info.height}@${info.fps} - " +
                        "audio ${info.audioSampleRate / 1000} kHz"
                )
            },
            onStats = { stats ->
                onStatus(
                    "RX %.1f fps | %.2f Mbps | loss %.2f%% | RTT %.0f ms | incomplete %d | frames %d"
                        .format(
                            stats.fps,
                            stats.megabits,
                            stats.lossPercent,
                            stats.rttMs,
                            stats.incompleteFrames,
                            stats.frames
                        )
                )
            }
        )

        return try {
            receiver.start()
            transport = receiver
            onStatus("Escuchando ON en UDP $port...")
            true
        } catch (error: Exception) {
            onStatus("ERROR ${error.message}")
            release()
            false
        }
    }

    fun release() {
        transport?.close()
        transport = null
        playback?.stop()
        playback = null
        decoder?.release()
        decoder = null
    }

    val isRunning: Boolean get() = transport != null
}
