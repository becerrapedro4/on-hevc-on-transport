package com.on.mobile

import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.projection.MediaProjection
import android.os.Handler
import android.os.Looper
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.concurrent.thread

data class SenderConfig(
    val host: String,
    val port: Int,
    val profile: OnProfile
)

/**
 * Sender pipeline:
 *   MediaProjection -> VirtualDisplay -> HEVC encoder (Surface) -> ON video
 *   AudioPlaybackCapture -> Opus -> ON audio
 */
class SenderEngine(
    private val projection: MediaProjection,
    private val densityDpi: Int,
    config: SenderConfig,
    private val onStatus: (String) -> Unit
) {
    private val profile = config.profile
    private val host = config.host
    private val port = config.port
    private val mainHandler = Handler(Looper.getMainLooper())
    private val closing = AtomicBoolean(false)

    private var transport: OnSender? = null
    private var encoder: HevcEncoder? = null
    private var audio: AudioCapture? = null
    private var display: VirtualDisplay? = null
    private var statsThread: Thread? = null

    @Volatile private var running = false

    private val projectionCallback = object : MediaProjection.Callback() {
        override fun onStop() {
            if (closing.compareAndSet(false, true)) {
                onStatus("Proyección detenida por el usuario")
                release()
            }
        }
    }

    val isRunning: Boolean get() = running

    fun start(): Boolean {
        val sender = try {
            OnSender(host, port) {
                OnProtocol.SessionInfo(
                    profile.width,
                    profile.height,
                    profile.fps,
                    OnAudioProfile.SAMPLE_RATE,
                    OnAudioProfile.CHANNELS
                )
            }
        } catch (error: Exception) {
            onStatus("ERROR dirección remota '$host': ${error.message}")
            return false
        }

        sender.start()
        transport = sender

        val hevc = HevcEncoder(
            profile,
            { data, keyframe, ptsMs -> sender.sendVideo(data, keyframe, ptsMs) },
            { message -> onStatus("ERROR $message") }
        )
        if (!hevc.start()) {
            sender.close()
            transport = null
            return false
        }
        encoder = hevc

        projection.registerCallback(projectionCallback, mainHandler)

        display = try {
            projection.createVirtualDisplay(
                "ON Mobile",
                profile.width,
                profile.height,
                densityDpi,
                DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,
                hevc.surface,
                null,
                null
            )
        } catch (error: Exception) {
            onStatus("ERROR VirtualDisplay: ${error.message}")
            release()
            return false
        }

        hevc.requestKeyFrame()

        // System audio is optional: some apps/content forbid playback capture.
        val capture = AudioCapture(
            projection,
            { packet, ptsMs -> sender.sendAudio(packet, ptsMs) },
            { message -> onStatus("Aviso: $message") }
        )
        audio = if (capture.start()) capture else null

        running = true
        val audioState = if (audio != null) "audio Opus 48 kHz" else "solo video"
        onStatus(
            "Enviando ${profile.width}x${profile.height}@${profile.fps} " +
                "(HEVC ${profile.bitrate / 1_000_000} Mbps) a $host:$port - $audioState"
        )

        statsThread = thread(name = "on-sender-stats") {
            while (running) {
                try {
                    Thread.sleep(1000)
                } catch (_: InterruptedException) {
                    break
                }
                if (!running) break
                val stats = sender.stats()
                val audioStateNow = if (audio != null) "audio on" else "audio off"
                onStatus(
                    "TX %.1f fps | %.2f Mbps | RTT %.0f ms | frames %d | %s".format(
                        stats.fps,
                        stats.megabits,
                        stats.rttMs,
                        stats.frames,
                        audioStateNow
                    )
                )
            }
        }
        return true
    }

    fun release() {
        if (running) {
            running = false
        }
        statsThread?.join(300)
        statsThread = null

        audio?.stop()
        audio = null

        try {
            display?.release()
        } catch (_: Exception) {
        }
        display = null

        encoder?.release()
        encoder = null

        transport?.close()
        transport = null

        try {
            projection.unregisterCallback(projectionCallback)
        } catch (_: Exception) {
        }
        try {
            projection.stop()
        } catch (_: Exception) {
        }
    }
}
