package com.on.mobile.on

/** Fuente ON de salida (video + audio) anunciada en la red local. */
class OnSender(val name: String) {

    private val handle: Long = OnNative.sendCreate(name)

    @Volatile
    private var closed = false

    val isValid: Boolean
        get() = handle != 0L

    init {
        // El anuncio necesita el puerto que abrió el listener nativo.
        if (handle != 0L) OnNative.advertise(handle, name)
    }

    fun sendVideo(rgba: ByteArray, width: Int, height: Int, fps: Int) {
        if (closed || handle == 0L || width <= 0 || height <= 0) return
        OnNative.sendVideo(handle, rgba, width, height, fps, 1)
    }

    fun sendAudio(pcm: FloatArray, samples: Int, channels: Int, sampleRate: Int) {
        if (closed || handle == 0L || samples <= 0) return
        OnNative.sendAudio(handle, pcm, samples, channels, sampleRate)
    }

    fun connections(): Int {
        if (closed || handle == 0L) return 0
        return OnNative.sendConnections(handle)
    }

    fun close() {
        if (closed) return
        closed = true
        if (handle != 0L) {
            OnNative.stopAdvertise(handle)
            OnNative.sendDestroy(handle)
        }
    }
}
