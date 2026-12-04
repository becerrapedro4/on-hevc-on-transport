package com.on.mobile.usb

import android.content.Context
import com.on.mobile.on.OnNative
import com.on.mobile.on.OnSender

/** Cámara UVC capturada por USB y publicada como fuente ON. */
class UvcOnSource(private val context: Context) {

    var onStatus: ((String) -> Unit)? = null

    /** Copia de cada cuadro capturado, para la vista previa de la app. */
    var onPreview: ((rgba: ByteArray, width: Int, height: Int) -> Unit)? = null

    private var sender: OnSender? = null
    private var streamer: UvcStreamer? = null

    val isRunning: Boolean
        get() = streamer != null

    fun start(camera: UvcCamera, name: String, preferredHeight: Int = 720): Boolean {
        stop()
        if (!OnNative.init()) {
            onStatus?.invoke("El runtime de ON no está disponible")
            return false
        }
        val created = OnSender(name)
        if (!created.isValid) {
            onStatus?.invoke("No se pudo crear la fuente ON")
            return false
        }
        val capture = UvcStreamer(
            context = context,
            camera = camera,
            preferredHeight = preferredHeight,
            onFrame = { rgba, width, height, fps ->
                created.sendVideo(rgba, width, height, fps)
                onPreview?.invoke(rgba, width, height)
            },
            onStatus = { message -> onStatus?.invoke(message) }
        )
        if (!capture.start()) {
            created.close()
            return false
        }
        sender = created
        streamer = capture
        return true
    }

    fun stop() {
        streamer?.stop()
        streamer = null
        sender?.close()
        sender = null
    }
}
