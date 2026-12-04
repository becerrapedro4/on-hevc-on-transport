package com.on.mobile.router

import com.on.mobile.on.OnReceiverController
import com.on.mobile.on.OnSender
import com.on.mobile.on.OnSource
import kotlinx.coroutines.CoroutineScope
import kotlin.math.roundToInt

/**
 * Una salida del router: recibe una fuente ON de la red y la vuelve a anunciar
 * con nombre propio, sin pasar por el visor.
 *
 * El cuadro llega en RGBA tal como lo entrega libndi y se reenvía en el mismo
 * formato, así que el router no reescala, no convierte color ni suma latencia de
 * composición. El audio viaja por el mismo camino, bloque a bloque.
 */
class OnRoute(private val scope: CoroutineScope) {

    private val receiver = OnReceiverController()

    private var sender: OnSender? = null

    /** Nombre con el que la salida se anuncia en la red. */
    var outputName: String = ""
        private set

    /** Fuente que se está reemitiendo. */
    var source: OnSource? = null
        private set

    /**
     * Fps medidos del flujo entrante. Se anuncian en la salida para que el
     * receptor sepa el ritmo real; hasta la primera medición se usa 30.
     */
    @Volatile
    private var fps = 30

    /** Medidas del flujo que pasa por la salida; se entregan en el hilo principal. */
    var onStats: ((fps: Float, mbps: Float, width: Int, height: Int) -> Unit)? = null

    val isRunning: Boolean
        get() = sender != null

    /** Pone la salida al aire con [source]. Devuelve false si ON no la creó. */
    fun start(outputName: String, source: OnSource): Boolean {
        stop()
        val created = OnSender(outputName)
        if (!created.isValid) return false
        sender = created
        this.outputName = outputName
        this.source = source

        receiver.onRgbaFrame = { rgba, width, height ->
            created.sendVideo(rgba, width, height, fps.coerceIn(1, 120))
        }
        receiver.start(
            scope = scope,
            source = source,
            // El router no reproduce el audio en el teléfono: sólo lo reenvía.
            audioEnabled = { false },
            onAudio = { pcm, samples, channels, rate ->
                created.sendAudio(pcm, samples, channels, rate)
            },
            onStats = { stats ->
                if (stats.fps > 1f) fps = stats.fps.roundToInt().coerceIn(1, 120)
                onStats?.invoke(stats.fps, stats.mbps, stats.width, stats.height)
            }
        )
        return receiver.isRunning
    }

    /** Receptores ON conectados a esta salida. */
    fun connections(): Int = sender?.connections() ?: 0

    fun stop() {
        receiver.onRgbaFrame = null
        receiver.stop()
        sender?.close()
        sender = null
        source = null
    }
}
