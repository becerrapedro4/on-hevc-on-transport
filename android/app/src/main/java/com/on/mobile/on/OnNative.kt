package com.on.mobile.on

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.util.Log
import java.text.Normalizer
import java.util.concurrent.ConcurrentHashMap

/**
 * Enlace con el puente nativo de Open Media Transport.
 *
 * El emisor abre un listener TCP (puerto 6400 y siguientes) y cada receptor se
 * conecta y se suscribe con `<ONSubscribe .../>`. El anuncio y el descubrimiento
 * van por DNS-SD (`_on._tcp`) con NsdManager, que es lo que hace que la fuente
 * aparezca en vMix, OBS o el visor de ON.
 */
object OnNative {

    init {
        System.loadLibrary("on_app")
    }

    private const val TAG = "OnNative"
    private const val SERVICE_TYPE = "_on._tcp"

    external fun init(): Boolean

    external fun sdkVersion(): String

    external fun sendCreate(name: String): Long

    /** Puerto TCP donde escucha la fuente; hace falta para el anuncio DNS-SD. */
    external fun sendPort(handle: Long): Int

    external fun sendVideo(handle: Long, rgba: ByteArray, width: Int, height: Int, fpsNum: Int, fpsDen: Int)

    external fun sendAudio(handle: Long, pcm: FloatArray, samples: Int, channels: Int, sampleRate: Int)

    external fun sendConnections(handle: Long): Int

    external fun sendDestroy(handle: Long)

    external fun recvCreate(name: String, url: String, lowBandwidth: Boolean): Long

    /**
     * Espera un frame. Devuelve [tipo, ancho, alto, samples, canales, sampleRate]
     * donde tipo es 1 = video, 2 = audio, 7 = el cuadro no entraba en el búfer,
     * 0 = sin datos.
     */
    external fun recvPoll(handle: Long, rgba: ByteArray, pcm: FloatArray, timeoutMs: Int): IntArray?

    external fun recvDestroy(handle: Long)

    // ------------------------------------------------------------ anuncio --

    /** Anuncia la fuente en la red con su nombre y el puerto del listener. */
    fun advertise(handle: Long, name: String) {
        val port = sendPort(handle)
        if (port <= 0) return
        Nsd.publish(handle, normalizeName(name), port)
    }

    fun stopAdvertise(handle: Long) {
        Nsd.unpublish(handle)
    }

    /**
     * Los receptores descartan en silencio los anuncios cuyo nombre no lleva un
     * par de paréntesis, así que se agrega uno cuando falta.
     */
    fun normalizeName(raw: String): String {
        var clean = Normalizer.normalize(raw, Normalizer.Form.NFD)
            .replace(Regex("\\p{M}+"), "")
            .replace(Regex("[^A-Za-z0-9 ()._-]"), "_")
            .trim()
        if (clean.isEmpty()) clean = "ON"
        if (!clean.contains('(') || !clean.contains(')')) clean = "$clean (ON)"
        return if (clean.length > 60) clean.take(56) + "ON)" else clean
    }

    // ------------------------------------------------------ descubrimiento --

    fun findCreate(extraIps: String): Long {
        // ON no tiene consulta unicast ni servidor Discovery propio: todo pasa
        // por DNS-SD en la red local. Se acepta el argumento para no cambiar la
        // interfaz que usan el monitor y el router.
        Nsd.startDiscovery()
        return 1L
    }

    /** Devuelve entradas "nombre\ton://ip:puerto" de las fuentes visibles. */
    fun findSources(handle: Long, timeoutMs: Int): Array<String>? {
        Nsd.startDiscovery()
        return Nsd.snapshot(timeoutMs)
    }

    fun findDestroy(handle: Long) {
        // El descubrimiento es compartido por monitor y router: se mantiene vivo
        // mientras la app esté en primer plano.
    }

    fun attach(context: Context) {
        Nsd.attach(context.applicationContext)
    }

    private object Nsd {

        private var manager: NsdManager? = null

        @Volatile
        private var discovering = false

        private val registrations = ConcurrentHashMap<Long, NsdManager.RegistrationListener>()

        /** Servicios resueltos por nombre de instancia. */
        private val services = LinkedHashMap<String, String>() // nombre -> on://ip:puerto

        private val lock = Object()
        private val resolving = HashSet<String>()

        fun attach(context: Context) {
            if (manager == null) {
                manager = context.getSystemService(Context.NSD_SERVICE) as? NsdManager
            }
        }

        fun publish(handle: Long, name: String, port: Int) {
            val nsd = manager ?: return
            unpublish(handle)
            val info = NsdServiceInfo().apply {
                serviceName = name
                serviceType = SERVICE_TYPE
                setPort(port)
            }
            val listener = object : NsdManager.RegistrationListener {
                override fun onServiceRegistered(registered: NsdServiceInfo) {
                    Log.i(TAG, "Anunciada «${registered.serviceName}» en $port/$SERVICE_TYPE")
                }

                override fun onRegistrationFailed(info: NsdServiceInfo, errorCode: Int) {
                    Log.w(TAG, "No se pudo anunciar «$name»: $errorCode")
                }

                override fun onServiceUnregistered(info: NsdServiceInfo) = Unit

                override fun onUnregistrationFailed(info: NsdServiceInfo, errorCode: Int) = Unit
            }
            registrations[handle] = listener
            runCatching { nsd.registerService(info, NsdManager.PROTOCOL_DNS_SD, listener) }
                .onFailure { Log.w(TAG, "registerService falló: ${it.message}") }
        }

        fun unpublish(handle: Long) {
            val nsd = manager ?: return
            val listener = registrations.remove(handle) ?: return
            runCatching { nsd.unregisterService(listener) }
        }

        fun startDiscovery() {
            val nsd = manager ?: return
            if (discovering) return
            discovering = true
            val listener = object : NsdManager.DiscoveryListener {
                override fun onDiscoveryStarted(serviceType: String) {
                    Log.i(TAG, "Buscando fuentes ON")
                }

                override fun onServiceFound(info: NsdServiceInfo) {
                    resolve(info)
                }

                override fun onServiceLost(info: NsdServiceInfo) {
                    synchronized(lock) {
                        services.remove(info.serviceName)
                        lock.notifyAll()
                    }
                }

                override fun onDiscoveryStopped(serviceType: String) {
                    discovering = false
                }

                override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) {
                    discovering = false
                    Log.w(TAG, "Descubrimiento falló: $errorCode")
                }

                override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) {
                    discovering = false
                }
            }
            runCatching { nsd.discoverServices(SERVICE_TYPE, NsdManager.PROTOCOL_DNS_SD, listener) }
                .onFailure {
                    discovering = false
                    Log.w(TAG, "discoverServices falló: ${it.message}")
                }
        }

        private fun resolve(info: NsdServiceInfo) {
            val nsd = manager ?: return
            val key = info.serviceName ?: return
            synchronized(resolving) {
                if (!resolving.add(key)) return
            }
            @Suppress("DEPRECATION")
            nsd.resolveService(info, object : NsdManager.ResolveListener {
                override fun onResolveFailed(serviceInfo: NsdServiceInfo, errorCode: Int) {
                    synchronized(resolving) { resolving.remove(key) }
                }

                override fun onServiceResolved(resolved: NsdServiceInfo) {
                    synchronized(resolving) { resolving.remove(key) }
                    val host = resolved.host?.hostAddress ?: return
                    val address = "on://$host:${resolved.port}"
                    synchronized(lock) {
                        services[resolved.serviceName ?: key] = address
                        lock.notifyAll()
                    }
                }
            })
        }

        fun snapshot(timeoutMs: Int): Array<String>? {
            val deadline = System.currentTimeMillis() + timeoutMs
            synchronized(lock) {
                while (services.isEmpty()) {
                    val left = deadline - System.currentTimeMillis()
                    if (left <= 0) break
                    runCatching { lock.wait(left) }
                }
                return services.map { (name, url) -> "$name\t$url" }.toTypedArray()
            }
        }
    }
}
