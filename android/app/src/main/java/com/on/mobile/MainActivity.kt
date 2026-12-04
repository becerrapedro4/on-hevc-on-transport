package com.on.mobile

import android.Manifest
import android.app.Activity
import android.app.PictureInPictureParams
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color as AndroidColor
import android.graphics.Paint
import android.graphics.Rect
import android.hardware.camera2.CaptureRequest
import android.hardware.usb.UsbManager
import android.media.projection.MediaProjectionManager
import android.net.ConnectivityManager
import android.net.Network
import android.net.NetworkCapabilities
import android.net.wifi.WifiManager
import android.content.res.Configuration
import android.os.Build
import android.util.Rational
import android.view.SurfaceView
import android.view.WindowManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.provider.OpenableColumns
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.core.CameraSelector
import androidx.camera.view.PreviewView
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.gestures.detectTransformGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalDrawerSheet
import androidx.compose.material3.ModalNavigationDrawer
import androidx.compose.material3.DrawerValue
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberDrawerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.listSaver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.layout
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Constraints
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.on.mobile.camera.CameraLens
import com.on.mobile.camera.CameraRequest
import com.on.mobile.camera.CameraSession
import com.on.mobile.media.AudioOnSource
import com.on.mobile.media.MediaItem
import com.on.mobile.media.MediaKind
import com.on.mobile.media.MediaPlaylistPlayer
import com.on.mobile.on.OnDiscovery
import com.on.mobile.on.OnNative
import com.on.mobile.on.OnReceiverController
import com.on.mobile.on.StreamStats
import com.on.mobile.on.OnSource
import com.on.mobile.router.OnRoute
import com.on.mobile.usb.UvcCamera
import com.on.mobile.usb.UvcCameras
import com.on.mobile.usb.UvcOnSource
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.net.Inet4Address
import java.net.NetworkInterface
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlin.math.abs
import kotlin.math.ln
import kotlin.math.min
import kotlin.math.pow
import kotlin.math.roundToInt

class MainActivity : ComponentActivity() {
    override fun onPictureInPictureModeChanged(
        isInPictureInPictureMode: Boolean,
        newConfig: Configuration
    ) {
        super.onPictureInPictureModeChanged(isInPictureInPictureMode, newConfig)
        pipActive.value = isInPictureInPictureMode
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // Cualquier fallo queda anotado y se muestra al abrir la app otra vez.
        CrashLog.install(this)
        lastCrashText = CrashLog.take(this)?.let { CrashLog.summary(it) }
        // Si abrieron la app con «Abrir con ON App», el archivo va a Multimedia.
        collectViewIntent(intent)
        enableMulticast()
        // Los datos móviles no pueden llevarse el multicast de ON.
        bindToLocalNetwork(this)
        // Las IPs extra guardadas entran antes de que una pestaña cree el finder.
        OnDiscovery.configure(
            getSharedPreferences("on_monitor", MODE_PRIVATE)
                .getString("extra_ips", "").orEmpty()
        )
        // Always keep screen on while camera or monitor is active
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        setContent {
            OnAppTheme {
                OnBackdrop { AppRoot() }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        // «Abrir con ON App» con la app ya abierta: el archivo va a la lista.
        collectViewIntent(intent)
        // Con la app abierta, conectar una cámara lleva a su pestaña.
        if (intent.action == UsbManager.ACTION_USB_DEVICE_ATTACHED) usbAttachSignal.intValue++
    }

    /** ON usa mDNS/multicast para descubrir fuentes: sin este lock el descubrimiento falla. */
    private fun enableMulticast() {
        MulticastLock.ensure(applicationContext)
    }
}

/**
 * Lock de multicast de Android. Sin él el sistema filtra el multicast entrante y
 * el anuncio mDNS de la fuente ON deja de llegar a los receptores (vMix), aunque
 * el monitor de la propia app la siga viendo por bucle local.
 *
 * Se guarda en un objeto: si el lock vive en una variable local, el recolector lo
 * libera al primer GC —por ejemplo al empezar una grabación— y el envío ON
 * desaparece de la red sin ningún aviso.
 */
private object MulticastLock {

    private var lock: WifiManager.MulticastLock? = null

    /** El sistema esta entregando multicast ahora mismo. */
    val held: Boolean
        get() = lock?.isHeld == true

    /** Pide el lock una sola vez y lo conserva mientras viva la app. */
    fun ensure(context: Context) {
        if (lock?.isHeld == true) return
        runCatching {
            val wifi = context.applicationContext
                .getSystemService(Context.WIFI_SERVICE) as? WifiManager ?: return
            lock = wifi.createMulticastLock("on-app").apply {
                setReferenceCounted(false)
                acquire()
            }
        }
    }
}

/**
 * Fija los sockets del proceso a una red local. Con datos móviles activos,
 * Android manda el multicast por la interfaz por defecto (la celular): el
 * anuncio ON no llega a la LAN y el monitor solo encuentra las fuentes del
 * propio telefono, aunque la IP manual funcione por unicast.
 *
 * Se acepta cualquier placa local —Wi-Fi, Ethernet por adaptador USB-C o
 * tethering USB— y solo se fija cuando la red por defecto no es local. Antes se
 * exigía Wi-Fi: con el telefono en una LAN por cable el proceso quedaba atado a
 * una Wi-Fi ausente y las fuentes de esa red no aparecían.
 */
private var boundNetwork: Network? = null

/** Placas que sirven para ON: la LAN del telefono, sea por aire o por cable. */
private fun isLocalTransport(caps: NetworkCapabilities?): Boolean = caps != null && (
    caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) ||
        caps.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) ||
        caps.hasTransport(NetworkCapabilities.TRANSPORT_USB)
    )

private fun bindToLocalNetwork(context: Context): Boolean = runCatching {
    val manager = context.getSystemService(Context.CONNECTIVITY_SERVICE)
        as? ConnectivityManager ?: return@runCatching false
    val active = manager.activeNetwork
    // Si la red por defecto ya es local no hay que tocar nada: fijarla a otra
    // tomaba mal las rutas y, con varias redes, reiniciaba la búsqueda sin parar.
    if (isLocalTransport(active?.let { manager.getNetworkCapabilities(it) })) {
        if (boundNetwork != null) {
            manager.bindProcessToNetwork(null)
            boundNetwork = null
        }
        return@runCatching false
    }
    val local = manager.allNetworks.firstOrNull { network ->
        isLocalTransport(manager.getNetworkCapabilities(network))
    } ?: return@runCatching false
    // Rebindeár cada dos segundos movía las tomas de libndi bajo sus pies y la
    // hacía caer al volver a buscar fuentes: sólo se cambia si cambió la red.
    if (boundNetwork == local) return@runCatching false
    manager.bindProcessToNetwork(local)
    boundNetwork = local
    true
}.getOrDefault(false)

/** Fija los sockets a una red local y rehace el finder si cambió la red. */
private fun ensureLocalBinding(context: Context) {
    if (bindToLocalNetwork(context)) OnDiscovery.restart()
}

/**
 * Red por la que sale la emisión: sin una placa local (Wi-Fi o cable) no hay ON
 * en la LAN. El estado de multicast dice si Android esta entregando el anuncio
 * mDNS de las demas fuentes.
 */
private data class LocalNetwork(
    val local: Boolean,
    val transport: String,
    val address: String,
    val multicast: Boolean
) {
    val label: String
        get() {
            if (!local) return "datos móviles (sin red local)"
            val name = transport.ifBlank { "Red local" }
            return if (address.isBlank()) "$name sin dirección" else "$name $address"
        }
}

private fun localNetwork(context: Context): LocalNetwork {
    var transport = ""
    var address = ""
    runCatching {
        val manager = context.getSystemService(Context.CONNECTIVITY_SERVICE)
            as? ConnectivityManager ?: return@runCatching
        val active = manager.activeNetwork
        val activeCaps = active?.let { manager.getNetworkCapabilities(it) }
        // La red activa manda; si es la celular se busca una placa local, que es
        // por donde tiene que salir ON.
        val network = if (isLocalTransport(activeCaps)) {
            active
        } else {
            manager.allNetworks.firstOrNull { candidate ->
                isLocalTransport(manager.getNetworkCapabilities(candidate))
            }
        } ?: return@runCatching
        val caps = manager.getNetworkCapabilities(network)
        transport = when {
            caps?.hasTransport(NetworkCapabilities.TRANSPORT_ETHERNET) == true -> "Ethernet"
            caps?.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) == true -> "Wi-Fi"
            caps?.hasTransport(NetworkCapabilities.TRANSPORT_USB) == true -> "USB"
            else -> "Red local"
        }
        // Dirección de esa red concreta: recorrer las interfaces elegía la placa
        // equivocada cuando hay cable y Wi-Fi a la vez.
        address = manager.getLinkProperties(network)?.linkAddresses
            ?.mapNotNull { it.address as? Inet4Address }
            ?.firstOrNull { !it.isLoopbackAddress && !it.isLinkLocalAddress }
            ?.hostAddress.orEmpty()
    }
    if (address.isBlank()) {
        runCatching {
            val interfaces = NetworkInterface.getNetworkInterfaces().toList()
                .filter { it.isUp && !it.isLoopback }
            for (nic in interfaces) {
                for (entry in nic.inetAddresses) {
                    val ip = entry as? Inet4Address ?: continue
                    if (ip.isLoopbackAddress || ip.isLinkLocalAddress) continue
                    address = ip.hostAddress.orEmpty()
                    break
                }
                if (address.isNotBlank()) break
            }
        }
    }
    return LocalNetwork(
        transport.isNotEmpty() || address.isNotBlank(),
        transport,
        address,
        MulticastLock.held
    )
}


/** Muestra u oculta las barras del sistema para el visor a pantalla completa. */
private fun setSystemBarsVisible(activity: Activity?, visible: Boolean) {
    val window = activity?.window ?: return
    val controller = WindowCompat.getInsetsController(window, window.decorView)
    controller.systemBarsBehavior =
        WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
    if (visible) {
        controller.show(WindowInsetsCompat.Type.systemBars())
    } else {
        controller.hide(WindowInsetsCompat.Type.systemBars())
    }
}

private enum class Screen {
    HOME, CAMERA, SETTINGS, SCREEN, MULTIMEDIA, UVC, AUDIO, MONITOR, ROUTER, DISCOVERY
}

/** Tipo de fuente de audio para la emisión ON. */
private enum class AudioSource {
    MICROPHONE,
    SYSTEM,
    MIXED
}

/** Cámara USB conectada con la app ya abierta: lleva al visor de esa fuente. */
private val usbAttachSignal = mutableIntStateOf(0)

/** Archivos abiertos con «Abrir con ON App»; la pestaña Multimedia los consume. */
private val incomingMedia = mutableStateListOf<android.net.Uri>()

/** Guarda el archivo de un intent ACTION_VIEW para que Multimedia lo emita. */
private fun collectViewIntent(intent: Intent?) {
    if (intent?.action != Intent.ACTION_VIEW) return
    val uri = intent.data ?: return
    if (incomingMedia.none { it == uri }) incomingMedia.add(uri)
}

// ------------------------------------------------------------------- raíz ---



@Composable
private fun AppRoot() {
    val context = LocalContext.current
    val activity = context as? Activity
    val lifecycleOwner = LocalLifecycleOwner.current
    val scope = rememberCoroutineScope()
    val drawerState = rememberDrawerState(DrawerValue.Closed)

    // Si abrieron la app al conectar una cámara USB o al abrir un archivo con
    // «Abrir con ON App», arranca en esa pestaña.
    val openedFromUsb = activity?.intent?.action == UsbManager.ACTION_USB_DEVICE_ATTACHED
    val openedFromMedia = activity?.intent?.action == Intent.ACTION_VIEW
    var screen by rememberSaveable {
        mutableStateOf(
            when {
                openedFromUsb -> Screen.UVC
                openedFromMedia -> Screen.MULTIMEDIA
                else -> Screen.HOME
            }
        )
    }
    val camera = remember { CameraUi(context.applicationContext) }
    // La lista vive aquí y no dentro de MediaTab: al cambiar de pestaña la
    // pestaña se desmonta y su estado se perdería. Además se guarda en
    // preferencias para que siga ahí al volver a abrir la app.
    val playlist = rememberSaveable(stateSaver = mediaPlaylistSaver) {
        mutableStateOf(MediaPlaylistStore.load(context))
    }
    LaunchedEffect(playlist.value) {
        MediaPlaylistStore.save(context, playlist.value)
    }

    /** Cambia de pantalla cuidando que la cámara siga emitiendo donde corresponde. */
    val open: (Screen) -> Unit = { target ->
        screen = target
        if (target == Screen.CAMERA) {
            camera.session.previewVisible = true
            camera.previewView.scaleType = PreviewView.ScaleType.FILL_CENTER
        } else {
            // La cámara sigue abierta mientras ON esté al aire: así la fuente no
            // se corta al abrir el monitor ni otra pestaña.
            camera.session.previewVisible = false
            if (!camera.running) camera.stopPreview()
        }
    }

    // Permiso USB: apenas se conecta la cámara la app pide el acceso, aunque no
    // se esté en la pestaña Cámara USB. Si no se pide, el sistema no muestra el
    // aviso y el dispositivo queda sin autorizar (sólo lo abre otra app).
    val usbPermissionAction = remember { "${context.packageName}.USB_PERMISSION" }
    DisposableEffect(Unit) {
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(receiverContext: Context?, intent: Intent?) {
                if (intent?.action != UsbManager.ACTION_USB_DEVICE_ATTACHED) return
                UvcCameras.list(context)
                    .filter { !it.hasPermission }
                    .forEach { UvcCameras.requestPermission(context, it, usbPermissionAction) }
            }
        }
        val filter = IntentFilter(UsbManager.ACTION_USB_DEVICE_ATTACHED)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            context.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED)
        } else {
            context.registerReceiver(receiver, filter)
        }
        onDispose { runCatching { context.unregisterReceiver(receiver) } }
    }

    LaunchedEffect(usbAttachSignal.intValue) {
        if (usbAttachSignal.intValue > 0) screen = Screen.UVC
    }

    // Un archivo abierto con «Abrir con ON App» lleva a Multimedia, que lo emite.
    LaunchedEffect(incomingMedia.size) {
        if (incomingMedia.isNotEmpty()) screen = Screen.MULTIMEDIA
    }

    // El visor de cámara ocupa toda la pantalla: en él se ocultan las barras del
    // sistema en portrait y en landscape. En el resto de pantallas se muestran.
    LaunchedEffect(screen, drawerState.isOpen) {
        setSystemBarsVisible(activity, screen != Screen.CAMERA || drawerState.isOpen)
    }
    DisposableEffect(Unit) {
        onDispose {
            setSystemBarsVisible(activity, true)
            camera.session.stop()
        }
    }

    ModalNavigationDrawer(
        drawerState = drawerState,
        drawerContent = {
            MenuSheet(
                screen = screen,
                version = camera.version,
                onSelect = { target ->
                    open(target)
                    scope.launch { drawerState.close() }
                }
            )
        }
    ) {
        Box(Modifier.fillMaxSize()) {
            when (screen) {
                Screen.HOME -> ToolsHome(
                    onOpen = open,
                    onMenu = { scope.launch { drawerState.open() } }
                )
                Screen.CAMERA -> CameraScreen(
                    camera = camera,
                    lifecycleOwner = lifecycleOwner,
                    onMenu = { scope.launch { drawerState.open() } }
                )
                Screen.SETTINGS -> OnSettingsTab(
                    camera = camera,
                    lifecycleOwner = lifecycleOwner,
                    onMenu = { scope.launch { drawerState.open() } }
                )
                Screen.SCREEN -> ScreenTab(onMenu = { scope.launch { drawerState.open() } })
                Screen.MULTIMEDIA -> MediaTab(
                    playlist = playlist.value,
                    onPlaylistChange = { playlist.value = it },
                    onMenu = { scope.launch { drawerState.open() } }
                )
                Screen.UVC -> UvcTab(onMenu = { scope.launch { drawerState.open() } })
                Screen.AUDIO -> AudioTab(onMenu = { scope.launch { drawerState.open() } })
                Screen.MONITOR -> MonitorTab(onMenu = { scope.launch { drawerState.open() } })
                Screen.ROUTER -> RouterTab(onMenu = { scope.launch { drawerState.open() } })
                Screen.DISCOVERY -> DiscoveryTab(onMenu = { scope.launch { drawerState.open() } })
            }

            // Con la cámara al aire el resto de la app sigue usable: este aviso
            // recuerda qué se está emitiendo y vuelve al visor con un toque.
            if (screen != Screen.CAMERA && !pipActive.value && !monitorClean.value &&
                camera.running
            ) {
                LivePill(
                    on = camera.running,
                    onOpen = {
                        camera.session.previewVisible = true
                        screen = Screen.CAMERA
                    },
                    modifier = Modifier
                        .align(Alignment.TopCenter)
                        .windowInsetsPadding(WindowInsets.safeDrawing)
                        .padding(top = 8.dp)
                )
            }
        }
    }
}

// ------------------------------------------------------ estado de la cámara --

/** La app está en ventana flotante (picture-in-picture) mostrando el monitor. */
private val pipActive = mutableStateOf(false)

/** El monitor está en vista limpia: no se superpone ningún aviso de emisión. */
private val monitorClean = mutableStateOf(false)

/**
 * Aviso flotante de emisión: se muestra sobre las demás pestañas mientras la
 * cámara sigue transmitiendo como fuente ON.
 */
@Composable
private fun LivePill(
    on: Boolean,
    onOpen: () -> Unit,
    modifier: Modifier = Modifier
) {
    Row(
        modifier
            .clip(RoundedCornerShape(50))
            .background(Color(0xE60A1018))
            .border(1.dp, Color(0xFFFF3B30).copy(alpha = 0.65f), RoundedCornerShape(50))
            .clickable { onOpen() }
            .padding(horizontal = 12.dp, vertical = 7.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(7.dp)
    ) {
        Box(Modifier.size(7.dp).clip(CircleShape).background(Color(0xFFFF3B30)))
        Text(
            buildString {
                append("EN VIVO")
                if (on) append(" · ON")
            },
            fontSize = 10.sp,
            fontWeight = FontWeight.SemiBold,
            color = Color.White,
            maxLines = 1
        )
    }
}

/** Pone la app en ventana flotante con la forma del vídeo del monitor. */
private fun enterPip(activity: Activity?, aspect: Float = 16f / 9f) {
    if (activity == null || Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
    if (activity.isInPictureInPictureMode) return
    runCatching {
        val ratio = if (aspect >= 1f) Rational(16, 9) else Rational(9, 16)
        val params = PictureInPictureParams.Builder()
            .setAspectRatio(ratio)
            .build()
        activity.enterPictureInPictureMode(params)
    }
}

/** Último fallo no controlado, para mostrarlo en el estado de la cámara. */
private var lastCrashText: String? = null

/** Finder de ON compartido por toda la app: no se destruye nunca. */

/** Estado compartido entre el visor y la pantalla de ajustes. */
private class CameraUi(val appContext: Context) {
    val session = CameraSession(appContext)
    val previewView = PreviewView(appContext).apply {
        implementationMode = PreviewView.ImplementationMode.COMPATIBLE
        // FIT_CENTER: el visor enseña el cuadro completo que viaja por ON, sin
        // recortarlo para llenar la pantalla alta (eso cerraba el plano).
        scaleType = PreviewView.ScaleType.FIT_CENTER
    }

    /** Superficie del pipeline Camera2 (lentes físicas que CameraX no expone). */
    val surfaceView = SurfaceView(appContext)

    /** Visor propio: dibuja los cuadros de la cámara sin recomponer la pantalla. */
    val cameraView = CameraPreviewView(appContext)

    /** Preferencias de las salidas en vivo (se configuran desde el menú). */
    val prefs = appContext.getSharedPreferences("on_app", Context.MODE_PRIVATE)

    init {
        session.setSurfaceView(surfaceView)
    }

    var running by mutableStateOf(false)
    var previewing by mutableStateOf(false)
    // Lente física oculta abierta con Camera2: su vista va en un SurfaceView propio.
    var camera2Active by mutableStateOf(false)
    var status by mutableStateOf("Vista previa")

    init {
        lastCrashText?.let { status = "Último fallo: $it" }
    }
    var facing by mutableIntStateOf(CameraSelector.LENS_FACING_BACK)
    // Calidad, encuadre, audio y nombre salen de las preferencias: lo elegido en
    // «Ajustes ON» sigue ahí en la próxima apertura.
    var height by mutableIntStateOf(prefs.getInt("quality_height", 1080))
    var fps by mutableIntStateOf(prefs.getInt("quality_fps", 30))
    // Encuadre de la fuente ON: 16:9 recorta el sensor, 4:3 usa el sensor completo.
    var fullSensor by mutableStateOf(prefs.getBoolean("full_sensor", false))
    // La barra de zoom arranca cerrada: el visor queda despejado y la barra
    // sólo aparece cuando se pide desde el dock.
    var zoomShown by mutableStateOf(false)
    var withAudio by mutableStateOf(prefs.getBoolean("with_audio", true))
    var audioSource by mutableStateOf(
        AudioSource.values().first { it.name == prefs.getString("audio_source", AudioSource.MICROPHONE.name) }
    )
    var muted by mutableStateOf(false)
    var grid by mutableStateOf(true)
    var lenses by mutableStateOf(emptyList<CameraLens>())
    var lensIndex by mutableIntStateOf(0)
    var recording by mutableStateOf(false)
    var recordSeconds by mutableIntStateOf(0)
    var recordNotice by mutableStateOf<String?>(null)
    var connections by mutableIntStateOf(0)
    // Relación real del cuadro que entrega la lente (alto / ancho en vertical).
    var previewAspect by mutableFloatStateOf(0f)
    var zoom by mutableFloatStateOf(1f)
    var minZoom by mutableFloatStateOf(1f)
    var maxZoom by mutableFloatStateOf(1f)
    var exposure by mutableIntStateOf(0)
    var exposureRange by mutableStateOf(0..0)
    // Fps reales del sensor y nivel del micrófono para el medidor del visor.
    var measuredFps by mutableFloatStateOf(0f)
    var audioLevelLeft by mutableFloatStateOf(0f)
    var audioLevelRight by mutableFloatStateOf(0f)
    var audioGain by mutableFloatStateOf(prefs.getFloat("audio_gain", 1f))
    var version by mutableStateOf("")

    /** Nombre con el que la fuente se anuncia en la red ON. */
    var onName by mutableStateOf(
        prefs.getString("on_name", defaultOnName).orEmpty().ifBlank { defaultOnName }
    )

    // Controles pro: arrancan cerrados para no tapar el visor.
    var proOpen by mutableStateOf(false)
    var proParam by mutableStateOf(ProParam.EV)

    // ISO y obturación se manejan por separado, como en la cámara del sistema:
    // al tocar uno queda manual y el otro sigue en automático compensando el brillo.
    var isoManual by mutableStateOf(false)
    var shutterManual by mutableStateOf(false)
    var autoIso by mutableIntStateOf(400)
    var autoShutterDen by mutableIntStateOf(60)
    var isoIndex by mutableIntStateOf(0)
    var shutterIndex by mutableIntStateOf(0)
    var evIndex by mutableIntStateOf(0)
    var wbIndex by mutableIntStateOf(0)
    var focusIndex by mutableIntStateOf(0)
    var exposureStep by mutableFloatStateOf(1f / 3f)
    var isoRange by mutableStateOf(100..6400)
    var shutterDen by mutableIntStateOf(30)
    var focusManual by mutableStateOf(false)
    var focusDistance by mutableFloatStateOf(0f)
    var minFocusDistance by mutableFloatStateOf(0f)
    var wbMode by mutableIntStateOf(CaptureRequest.CONTROL_AWB_MODE_AUTO)
    var torch by mutableStateOf(false)
    var torchAvailable by mutableStateOf(false)

    /** Hay algún parámetro en manual: la exposición automática está apagada. */
    val aeManual: Boolean get() = isoManual || shutterManual
}

private fun CameraUi.refreshLens() {
    minZoom = session.minZoom.coerceIn(0.1f, 1f)
    maxZoom = session.maxZoom.coerceAtLeast(minZoom)
    exposureRange = session.exposureRange
    zoom = 1f.coerceIn(minZoom, maxZoom)
    isoRange = session.isoRange
    exposureStep = session.exposureStep
    minFocusDistance = session.minFocusDistance
    focusDistance = 0f
    isoManual = false
    shutterManual = false
    torch = false
    torchAvailable = session.hasFlash
    focusManual = false
    // En CameraX 0 es el índice neutro (0 EV), no el extremo del rango.
    evIndex = 0.coerceIn(exposureRange.first, exposureRange.last)
    exposure = evIndex
    wbIndex = 0
    focusIndex = 0
    isoIndex = isoValues().indexOf(400).takeIf { it >= 0 } ?: 0
    // Arranca en el obturador de 180°: la mitad del periodo de cuadro.
    val speeds = shutterValues()
    val preferred = speeds.minByOrNull { abs(it - fps * 2) } ?: speeds.first()
    shutterIndex = speeds.indexOf(preferred).coerceAtLeast(0)
    shutterDen = speeds[shutterIndex]
    autoShutterDen = shutterDen
    autoIso = isoValues().getOrElse(isoIndex) { 400 }
    lenses = session.rearLenses
    // La primera apertura usa la cámara trasera por defecto: el índice se ajusta
    // a la que el sensor tiene abierta de verdad, no a la primera de la lista.
    val active = lenses.indexOfFirst { it.id == session.cameraId }
    camera2Active = session.isCamera2Source
    if (session.previewAspect > 0f) previewAspect = session.previewAspect
    lensIndex = if (active >= 0) active
    else lensIndex.coerceIn(0, (lenses.size - 1).coerceAtLeast(0))
    session.setMuted(muted)
    applyPro()
}

/** Pasos fotográficos: la regla se mueve de marca en marca, sin saltos raros. */
private val isoStops = listOf(
    50, 64, 80, 100, 125, 160, 200, 250, 320, 400, 500, 640, 800,
    1000, 1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400
)
private fun CameraUi.isoValues(): List<Int> = isoStops.filter { it in isoRange }.ifEmpty { isoStops }

private fun CameraUi.shutterValues(): List<Int> =
    session.shutterValues(fps).ifEmpty { listOf(fps) }

private fun CameraUi.evCount(): Int =
    (exposureRange.last - exposureRange.first + 1).coerceAtLeast(1)

private fun CameraUi.wbLabel(): String =
    wbPresets[wbIndex.coerceIn(0, wbPresets.lastIndex)].first

/** ISO que se está usando: el elegido a mano o el que compensa la exposición. */
private fun CameraUi.effectiveIso(): Int {
    val stops = isoValues()
    return if (isoManual) stops[isoIndex.coerceIn(0, stops.lastIndex)]
    else autoIso.coerceIn(stops.first(), stops.last())
}

/** Denominador de obturación en uso (1/den segundos). */
private fun CameraUi.effectiveShutterDen(): Int {
    val speeds = shutterValues()
    return if (shutterManual) speeds[shutterIndex.coerceIn(0, speeds.lastIndex)]
    else autoShutterDen.coerceIn(speeds.min(), speeds.max())
}

/** Etiqueta de EV: «0» en el centro y con signo a los lados. */
private fun evText(index: Int, step: Float): String {
    val ev = index * step
    return if (abs(ev) < 0.01f) "0" else String.format("%+.1f", ev)
}

/** Rótulo de una marca de la regla: solo EV lleva números, cada 2 pasos. */
private fun CameraUi.proTickLabel(index: Int): String? {
    if (proParam != ProParam.EV) return null
    val ev = (exposureRange.first + index) * exposureStep
    val rounded = ev.roundToInt()
    if (abs(ev - rounded) > 0.02f) return null
    if (rounded % 2 != 0) return null
    return if (rounded == 0) "0" else String.format("%+d", rounded)
}

/** Cada parámetro indica si está en automático (como el icono «A» de MIUI). */
private fun CameraUi.proAuto(param: ProParam): Boolean = when (param) {
    ProParam.EV -> !aeManual
    ProParam.SHUTTER -> !shutterManual
    ProParam.ISO -> !isoManual
    ProParam.WB -> wbMode == CaptureRequest.CONTROL_AWB_MODE_AUTO
    ProParam.FOCUS -> !focusManual
}

/** Valor que muestra cada celda de la tira. */
private fun CameraUi.proValue(param: ProParam): String = when (param) {
    ProParam.EV -> if (aeManual) "—" else evText(evIndex, exposureStep)
    ProParam.SHUTTER -> "1/${effectiveShutterDen()}"
    ProParam.ISO -> effectiveIso().toString()
    ProParam.WB -> wbLabel()
    ProParam.FOCUS -> when {
        !focusManual -> "AF"
        focusDistance <= 0.01f -> "MF ∞"
        else -> String.format("MF %.2fm", 1f / focusDistance)
    }
}

private fun CameraUi.proCount(): Int = when (proParam) {
    ProParam.EV -> evCount()
    ProParam.SHUTTER -> shutterValues().size
    ProParam.ISO -> isoValues().size
    ProParam.WB -> wbPresets.size
    ProParam.FOCUS -> if (minFocusDistance > 0f) focusSteps else 1
}

private fun CameraUi.proIndex(): Int = when (proParam) {
    // La regla empieza en el extremo negativo del rango de compensación.
    ProParam.EV -> evIndex - exposureRange.first
    ProParam.SHUTTER -> shutterIndex
    ProParam.ISO -> isoIndex
    ProParam.WB -> wbIndex
    ProParam.FOCUS -> focusIndex
}

private fun CameraUi.proMin(): String = when (proParam) {
    ProParam.EV -> String.format("%+.1f", exposureRange.first * exposureStep)
    ProParam.SHUTTER -> "1/${shutterValues().first()}"
    ProParam.ISO -> isoValues().first().toString()
    ProParam.WB -> wbPresets.first().first
    ProParam.FOCUS -> "∞"
}

private fun CameraUi.proMax(): String = when (proParam) {
    ProParam.EV -> String.format("%+.1f", exposureRange.last * exposureStep)
    ProParam.SHUTTER -> "1/${shutterValues().last()}"
    ProParam.ISO -> isoValues().last().toString()
    ProParam.WB -> wbPresets.last().first
    ProParam.FOCUS ->
        if (minFocusDistance > 0f) String.format("%.1fm", 1f / minFocusDistance) else "∞"
}

/** Aplica el valor elegido en la regla al parámetro seleccionado. */
private fun CameraUi.setProIndex(value: Int) {
    when (proParam) {
        ProParam.EV -> {
            evIndex = (exposureRange.first + value)
                .coerceIn(exposureRange.first, exposureRange.last)
            applyEvComp()
        }
        ProParam.SHUTTER -> {
            shutterIndex = value
            shutterManual = true
            applyManualExposure()
        }
        ProParam.ISO -> {
            isoIndex = value
            isoManual = true
            applyManualExposure()
        }
        ProParam.WB -> {
            wbIndex = value
            applyWhiteBalance()
        }
        ProParam.FOCUS -> {
            focusIndex = value
            applyManualFocus()
        }
    }
}

private fun CameraUi.applyManualExposure() {
    val stops = isoValues()
    val speeds = shutterValues()
    isoIndex = isoIndex.coerceIn(0, stops.lastIndex)
    shutterIndex = shutterIndex.coerceIn(0, speeds.lastIndex)
    shutterDen = speeds[shutterIndex]
    autoIso = autoIso.coerceIn(stops.first(), stops.last())
    autoShutterDen = autoShutterDen.coerceIn(speeds.min(), speeds.max())
    if (!isoManual && !shutterManual) {
        // Todo automático: manda la cámara y solo se aplica la compensación EV.
        session.setManualExposure(false)
        session.setExposure(evIndex.coerceIn(exposureRange.first, exposureRange.last))
        return
    }
    session.setManualExposureValues(effectiveIso(), 1_000_000_000L / effectiveShutterDen())
}

/**
 * Cuando solo uno de los dos está en manual, el otro se ajusta solo para que el
 * cuadro no salte a negro ni a blanco (ISO u obturación automáticas).
 */
private fun CameraUi.autoExpose() {
    if (isoManual == shutterManual) return
    val luma = session.averageLuma
    if (luma <= 0.002f) return
    // 0,45 de luma equivale a un gris medio correctamente expuesto en vídeo.
    val stops = (ln(0.45f / luma) / ln(2f)).coerceIn(-0.4f, 0.4f)
    if (abs(stops) < 0.05f) return
    val factor = 2.0.pow(stops.toDouble())
    if (!isoManual) {
        val stopsList = isoValues()
        val next = (autoIso * factor).roundToInt()
            .coerceIn(stopsList.first(), stopsList.last())
        if (next == autoIso) return
        autoIso = next
    } else {
        val speeds = shutterValues()
        val ns = (1_000_000_000.0 / autoShutterDen * factor).toLong()
        val den = (1_000_000_000.0 / ns.coerceAtLeast(1L)).roundToInt()
            .coerceIn(speeds.min(), speeds.max())
        if (den == autoShutterDen) return
        autoShutterDen = den
    }
    applyManualExposure()
}

private fun CameraUi.applyEvComp() {
    isoManual = false
    shutterManual = false
    session.setManualExposure(false)
    exposure = evIndex.coerceIn(exposureRange.first, exposureRange.last)
    session.setExposure(exposure)
}

private fun CameraUi.applyWhiteBalance() {
    wbMode = wbPresets[wbIndex.coerceIn(0, wbPresets.lastIndex)].second
    session.setWhiteBalance(wbMode)
}

private fun CameraUi.applyManualFocus() {
    focusManual = true
    focusDistance = minFocusDistance * focusIndex / (focusSteps - 1).toFloat()
    session.setManualFocus(true, focusDistance)
}

/** Botón «A»: devuelve el parámetro seleccionado a automático. */
private fun CameraUi.resetProParam() {
    when (proParam) {
        ProParam.EV -> {
            evIndex = 0.coerceIn(exposureRange.first, exposureRange.last)
            exposure = evIndex
            applyEvComp()
        }
        ProParam.ISO -> {
            isoManual = false
            applyManualExposure()
        }
        ProParam.SHUTTER -> {
            shutterManual = false
            applyManualExposure()
        }
        ProParam.WB -> {
            wbIndex = 0
            applyWhiteBalance()
        }
        ProParam.FOCUS -> {
            focusManual = false
            focusDistance = 0f
            session.setManualFocus(false, 0f)
        }
    }
}

/** Vuelve a aplicar los ajustes pro tras reiniciar la sesión. */
private fun CameraUi.applyPro() {
    applyManualExposure()
    session.setManualFocus(focusManual, focusDistance)
    session.setWhiteBalance(wbMode)
}

/** Combinaciones de resolución y fps que recorre el chip de calidad. */
private val cameraQualityPresets = listOf(
    2160 to 30,
    1080 to 60,
    1080 to 50,
    1080 to 30,
    1080 to 25,
    1080 to 24,
    720 to 60,
    720 to 30
)

/** Pasa a la siguiente combinación de resolución y fps. */
private fun CameraUi.cycleQuality(lifecycleOwner: LifecycleOwner) {
    val current = cameraQualityPresets.indexOfFirst { it.first == height && it.second == fps }
    val next = cameraQualityPresets[(current + 1).mod(cameraQualityPresets.size)]
    height = next.first
    fps = next.second
    saveTransmissionSettings()
    restart(lifecycleOwner)
}

/** Ganancia del micrófono: 1×, 2×, 4× y 8×. */
private val audioGainSteps = listOf(1f, 2f, 4f, 8f)

private fun CameraUi.cycleAudioGain() {
    val index = audioGainSteps.indexOfFirst { abs(it - audioGain) < 0.01f }
    val next = audioGainSteps[(index + 1).mod(audioGainSteps.size)]
    audioGain = next
    session.setAudioGain(next)
    saveTransmissionSettings()
}

private fun CameraUi.cameraRequest(): CameraRequest = CameraRequest(
    lensFacing = facing,
    cameraId = if (facing == CameraSelector.LENS_FACING_BACK) {
        lenses.getOrNull(lensIndex)?.id
    } else {
        null
    },
    height = height,
    fps = fps,
    withAudio = withAudio,
    fullSensor = fullSensor,
    onName = onName
)

/** Deja la cámara encendida en el visor aunque no se esté emitiendo. */
private fun CameraUi.openPreview(lifecycleOwner: LifecycleOwner) {
    if (previewing) return
    // Antes de crear los sockets de ON, todo el proceso va por la Wi-Fi.
    ensureLocalBinding(appContext)
    // Si el lock se perdió (Wi-Fi reiniciado o un GC), se vuelve a pedir antes
    // de abrir la cámara: sin él la fuente ON no se anuncia en la red.
    MulticastLock.ensure(appContext)
    session.onStatus = { status = it }
    session.onRecordingStarted = {
        recording = true
        recordSeconds = 0
    }
    session.onRecordingFinished = { message ->
        recording = false
        recordNotice = message
    }
    // Los rangos reales (EV, ISO, obturación) solo valen cuando la cámara ya abrió.
    session.onCameraReady = {
        Handler(Looper.getMainLooper()).post { refreshLens() }
    }
    session.onPreviewFrame = { bitmap -> cameraView.setFrame(bitmap) }
    session.onAudioLevel = { left, right ->
        audioLevelLeft = left
        audioLevelRight = right
    }
    session.start(previewView, lifecycleOwner, cameraRequest())
    // La ganancia elegida en «Ajustes ON» se aplica en cada apertura.
    session.setAudioGain(audioGain)
    previewing = true
    status = "Vista previa"
    previewView.scaleType = PreviewView.ScaleType.FILL_CENTER
    Handler(Looper.getMainLooper()).postDelayed({ refreshLens() }, 1200)
}

/** Inicia la emisión ON reutilizando la vista previa ya abierta. */
private fun CameraUi.start(lifecycleOwner: LifecycleOwner) {
    openPreview(lifecycleOwner)
    session.onStatus = { status = it }
    running = session.startStreaming()
    if (!running) {
        status = "No se pudo iniciar la emisión"
    } else {
        // Si la salida no va por Wi-Fi, vMix no puede ver la fuente por más que
        // la app diga que está emitiendo.
        val net = localNetwork(appContext)
        status = "Enviando «$onName» · ${net.label}"
    }
}

/** Corta la emisión; la cámara sigue visible en el visor. */
private fun CameraUi.stop() {
    session.stopStreaming()
    running = false
    connections = 0
    if (previewing) status = "Vista previa"
}

private fun CameraUi.toggleRecording() {
    if (recording) {
        session.stopRecording()
    } else if (!session.startRecording()) {
        status = "Grabación no disponible"
    }
}

/** Abre una lente trasera concreta (gran angular, principal, tele). */
private fun CameraUi.selectLens(index: Int, lifecycleOwner: LifecycleOwner) {
    if (facing != CameraSelector.LENS_FACING_BACK) return
    if (index !in lenses.indices || index == lensIndex) return
    lensIndex = index
    restart(lifecycleOwner)
}

/** Rota entre las lentes traseras (ultra gran angular, principal, tele). */
private fun CameraUi.cycleLens(lifecycleOwner: LifecycleOwner) {
    if (facing != CameraSelector.LENS_FACING_BACK || lenses.size < 2) return
    selectLens((lensIndex + 1) % lenses.size, lifecycleOwner)
}

/** Cambia el encuadre de la fuente: 16:9 recortado o 4:3 con el sensor completo. */
private fun CameraUi.setFrame(fullSensor: Boolean, lifecycleOwner: LifecycleOwner) {
    if (this.fullSensor == fullSensor) return
    this.fullSensor = fullSensor
    saveTransmissionSettings()
    restart(lifecycleOwner)
}

/** Fija el aumento sobre la lente abierta (0,5× … máximo del sensor). */
private fun CameraUi.setZoomTo(ratio: Float) {
    zoom = ratio.coerceIn(minZoom, maxZoom)
    session.setZoom(zoom)
}

/**
 * Saltos de aumento del visor. Incluye el mínimo real del sensor, que en los
 * teléfonos con cámara lógica es el ultra gran angular (0,5×/0,6×).
 */
private fun CameraUi.zoomPresets(): List<Float> {
    if (facing != CameraSelector.LENS_FACING_BACK) return emptyList()
    val options = mutableListOf<Float>()
    if (minZoom < 0.95f) options += minZoom
    options += 1f
    listOf(2f, 3f, 5f).filter { it <= maxZoom + 0.02f }.forEach { options += it }
    return options.distinct().sorted()
}

/** Rótulo de aumento con coma decimal: «0,6×», «1×», «2,5×». */
private fun zoomLabel(ratio: Float): String {
    val tenths = (ratio * 10f).roundToInt()
    return if (tenths % 10 == 0) "${tenths / 10}×" else "${tenths / 10},${tenths % 10}×"
}

private fun CameraUi.stopPreview() {
    session.stop()
    previewing = false
    running = false
    status = "Fuente detenida"
}

/** Reinicia el pipeline con la nueva configuración (lente, resolución o audio). */
private fun CameraUi.restart(lifecycleOwner: LifecycleOwner) {
    if (!previewing) return
    val wasStreaming = running
    session.stop()
    previewing = false
    running = false
    status = "Reiniciando…"
    Handler(Looper.getMainLooper()).postDelayed({
        openPreview(lifecycleOwner)
        if (wasStreaming) running = session.startStreaming()
        Handler(Looper.getMainLooper()).postDelayed({ refreshLens() }, 1200)
    }, 280)
}

/** Nombre por defecto de la fuente cámara. */
private const val defaultOnName = "ON For Android"

/** Nombre limpio para ON: sin espacios sobrantes y con un tope de 60 caracteres. */
private fun cleanOnName(raw: String): String =
    raw.trim().replace('\n', ' ').take(60).ifBlank { defaultOnName }

/** Guarda en preferencias todo lo que se configura en «Ajustes ON». */
private fun CameraUi.saveTransmissionSettings() {
    prefs.edit()
        .putString("on_name", onName)
        .putInt("quality_height", height)
        .putInt("quality_fps", fps)
        .putBoolean("full_sensor", fullSensor)
        .putBoolean("with_audio", withAudio)
        .putString("audio_source", audioSource.name)
        .putFloat("audio_gain", audioGain)
        .apply()
}

/** Renombra la fuente; al aire la emisión se reinicia para anunciar el nombre nuevo. */
private fun CameraUi.setOnName(raw: String, lifecycleOwner: LifecycleOwner) {
    val clean = cleanOnName(raw)
    if (clean == onName) return
    onName = clean
    saveTransmissionSettings()
    restart(lifecycleOwner)
}

/** Fija resolución y fps de la fuente y reinicia el pipeline si hace falta. */
private fun CameraUi.setQuality(newHeight: Int, newFps: Int, lifecycleOwner: LifecycleOwner) {
    if (height == newHeight && fps == newFps) return
    height = newHeight
    fps = newFps
    saveTransmissionSettings()
    restart(lifecycleOwner)
}

/** Enciende o apaga el micrófono de la fuente ON. */
private fun CameraUi.setAudioSource(source: AudioSource, lifecycleOwner: LifecycleOwner) {
    when (source) {
        AudioSource.MICROPHONE -> {
            if (withAudio && !muted) return
            withAudio = true
            muted = false
        }
        AudioSource.SYSTEM -> {
            if (!withAudio) return
            withAudio = true
            muted = false
        }
        AudioSource.MIXED -> {
            if (withAudio && !muted) return
            withAudio = true
            muted = false
        }
    }
    saveTransmissionSettings()
    if (previewing) restart(lifecycleOwner) else session.setAudioEnabled(withAudio)
}


// ---------------------------------------------------------------- cámara ----

private val requiredPermissions = arrayOf(
    Manifest.permission.CAMERA,
    Manifest.permission.RECORD_AUDIO
)

private fun hasCameraPermissions(context: Context): Boolean = requiredPermissions.all {
    ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED
}

@Composable
private fun CameraScreen(
    camera: CameraUi,
    lifecycleOwner: LifecycleOwner,
    onMenu: () -> Unit
) {
    val context = LocalContext.current
    var granted by remember { mutableStateOf(hasCameraPermissions(context)) }
    val launcher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { granted = hasCameraPermissions(context) }
    var chrome by remember { mutableStateOf(true) }
    var focusRing by remember { mutableStateOf<Offset?>(null) }
    var netWarning by remember { mutableStateOf<String?>(null) }
    // El visor se encaja por encima del dock: se mide la distancia desde el
    // borde inferior de la pantalla hasta el dock, no el alto de las barras, así
    // el cuadro conserva su tamaño cuando se abren o cierran.
    var dockTop by remember { mutableFloatStateOf(0f) }
    var columnBottom by remember { mutableFloatStateOf(0f) }
    val bottomBars = (columnBottom - dockTop).roundToInt().coerceAtLeast(0)
    val density = LocalDensity.current

    LaunchedEffect(focusRing) {
        if (focusRing != null) {
            delay(1100)
            focusRing = null
        }
    }

    // Una fuente ON al aire sin Wi-Fi o con el multicast apagado no llega a
    // ningún receptor: se avisa de forma fija para que no parezca que sale.
    LaunchedEffect(camera.running) {
        while (camera.running) {
            // Si el lock se perdió, se recupera antes de avisar: el aviso es
            // para cuando de verdad no hay red o no hay multicast.
            MulticastLock.ensure(context)
            val net = withContext(Dispatchers.IO) { localNetwork(context) }
            netWarning = when {
                !net.local -> "ON al aire sin red local: la fuente no llega a la LAN"
                !net.multicast -> "ON al aire sin multicast: nadie puede descubrir la fuente"
                net.address.isBlank() -> "ON al aire sin dirección de red: no puede anunciarse"
                else -> null
            }
            delay(2000)
        }
        netWarning = null
    }

    LaunchedEffect(Unit) {
        if (!granted) launcher.launch(requiredPermissions)
        camera.version = runCatching { OnNative.sdkVersion() }.getOrDefault("")
    }

    // La actividad no se recrea al girar (configChanges): se avisa a la cámara
    // para que los cuadros salgan derechos con la orientación nueva.
    val configuration = LocalConfiguration.current
    LaunchedEffect(configuration.orientation) {
        camera.session.onDisplayRotated()
    }

    // La cámara se abre al entrar en el visor y sigue viéndose sin emitir.
    LaunchedEffect(granted) {
        if (granted) camera.openPreview(lifecycleOwner)
    }

    // Fps reales del sensor: lo que anuncia ON no siempre es lo que llega.
    LaunchedEffect(camera.previewing) {
        while (camera.previewing) {
            camera.measuredFps = camera.session.measuredFps
            delay(700)
        }
        camera.measuredFps = 0f
    }

    // Tally: la fuente está en uso si otro equipo se conecta a ella.
    LaunchedEffect(camera.running) {
        while (camera.running) {
            camera.connections = withContext(Dispatchers.IO) { camera.session.connections() }
            delay(700)
        }
        camera.connections = 0
    }

    // ISO u obturación automáticas: el parámetro libre se ajusta solo para que
    // el cuadro no se vaya a negro ni a blanco al mover el otro.
    LaunchedEffect(camera.isoManual, camera.shutterManual, camera.previewing) {
        while (camera.isoManual != camera.shutterManual && camera.previewing) {
            delay(350)
            camera.autoExpose()
        }
    }

    // Contador de grabación en la cabecera.
    LaunchedEffect(camera.recording) {
        if (!camera.recording) return@LaunchedEffect
        camera.recordSeconds = 0
        while (true) {
            delay(1000)
            camera.recordSeconds++
        }
    }

    LaunchedEffect(camera.recordNotice) {
        if (camera.recordNotice != null) {
            delay(4200)
            camera.recordNotice = null
        }
    }

    if (!granted) {
        Column(
            Modifier.fillMaxSize().padding(24.dp),
            verticalArrangement = Arrangement.Center
        ) {
            Text("Permisos necesarios", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(8.dp))
            Text(
                "ON For Android necesita la cámara y el micrófono para crear la fuente ON.",
                color = OnGlass.Muted
            )
            Spacer(Modifier.height(16.dp))
            PrimaryAction("Conceder permisos") { launcher.launch(requiredPermissions) }
        }
        return
    }

    BoxWithConstraints(
        Modifier
            .fillMaxSize()
            .background(Color.Black)
    ) {
        val landscape = maxWidth > maxHeight

        // El visor dibuja los mismos cuadros que van a ON con su proporción:
        // franjas negras si sobra espacio, nunca deformación. Abajo se reserva
        // siempre el alto del dock y no el de las barras: el cuadro no cambia de
        // tamaño al abrir o cerrar la barra de zoom o la tira pro.
        AndroidView(
            factory = { camera.cameraView },
            modifier = Modifier
                .fillMaxSize()
                .padding(
                    bottom = if (chrome && bottomBars > 0) {
                        with(density) { bottomBars.toDp() }
                    } else {
                        0.dp
                    }
                )
        )
        if (camera.grid) FramingGrid()

        // Al emitir queda una línea roja fija en el borde superior y, si otro
        // equipo está recibiendo la fuente, un tally estable debajo de la cabecera.
        if (camera.running) {
            Box(
                Modifier
                    .align(Alignment.TopCenter)
                    .fillMaxWidth()
                    .height(2.dp)
                    .background(Color(0xFFFF3B30))
            )
            TallyBadge(
                active = camera.connections > 0,
                modifier = Modifier
                    .align(Alignment.TopCenter)
                    .windowInsetsPadding(WindowInsets.safeDrawing)
                    .padding(top = 54.dp)
            )
        }

        // Aviso de red, fijo sobre el visor: mientras esté visible la fuente
        // ON no puede llegar a la LAN aunque la app diga que está emitiendo.
        netWarning?.let { message ->
            StatusPill(
                running = false,
                warning = true,
                text = message,
                modifier = Modifier
                    .align(Alignment.TopCenter)
                    .windowInsetsPadding(WindowInsets.safeDrawing)
                    .padding(top = 88.dp, start = 12.dp, end = 12.dp)
                    .widthIn(max = 360.dp)
            )
        }

        // Un toque enfoca ese punto; doble toque muestra u oculta los controles.
        Box(
            Modifier
                .fillMaxSize()
                .pointerInput(Unit) {
                    detectTapGestures(
                        onTap = { point ->
                            focusRing = point
                            camera.session.focusAt(
                                point.x / size.width.coerceAtLeast(1),
                                point.y / size.height.coerceAtLeast(1)
                            )
                        },
                        onDoubleTap = { chrome = !chrome }
                    )
                }
                .pointerInput(camera.maxZoom) {
                    // El zoom se hace con el gesto de dos dedos.
                    detectTransformGestures(panZoomLock = true) { _, _, zoomChange, _ ->
                        if (zoomChange == 1f) return@detectTransformGestures
                        val next = (camera.zoom * zoomChange)
                            .coerceIn(camera.minZoom, camera.maxZoom)
                        camera.zoom = next
                        camera.session.setZoom(next)
                    }
                }
        )

        val ring = focusRing
        if (ring != null) {
            Canvas(Modifier.fillMaxSize()) {
                drawCircle(
                    color = OnGlass.BlueBright,
                    radius = 30.dp.toPx(),
                    center = ring,
                    style = Stroke(width = 2.dp.toPx())
                )
                drawCircle(
                    color = Color.White.copy(alpha = 0.85f),
                    radius = 3.dp.toPx(),
                    center = ring
                )
            }
        }

        if (chrome) {
            TopBar(
                modifier = Modifier
                    .align(Alignment.TopCenter)
                    .windowInsetsPadding(WindowInsets.safeDrawing),
                recording = camera.recording,
                recordSeconds = camera.recordSeconds,
                trailing = {
                    // Si la lente no abrió, el aviso ocupa dos líneas y un toque
                    // reinicia el pipeline en el acto.
                    val cameraFailed = camera.status.startsWith("No se pudo") ||
                        camera.status.startsWith("La lente")
                    StatusPill(
                        running = camera.running,
                        text = camera.status,
                        modifier = Modifier.widthIn(max = if (landscape) 300.dp else 210.dp),
                        maxLines = if (cameraFailed) 2 else 1,
                        onTap = if (cameraFailed) {
                            { camera.restart(lifecycleOwner) }
                        } else {
                            null
                        }
                    )
                },
                onMenu = onMenu
            )

            Column(
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .windowInsetsPadding(WindowInsets.safeDrawing)
                    .padding(horizontal = 10.dp, vertical = 10.dp)
                    .onGloballyPositioned { position ->
                        columnBottom = position.boundsInRoot().bottom
                    },
                horizontalAlignment = Alignment.CenterHorizontally
            ) {
                camera.recordNotice?.let { message ->
                    StatusPill(
                        running = false,
                        text = message,
                        modifier = Modifier.padding(bottom = 8.dp)
                    )
                }
                // Nivel del micrófono y ganancia de entrada, sobre el dock.
                if (camera.withAudio && !camera.muted && camera.previewing) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        modifier = Modifier.padding(bottom = 6.dp)
                    ) {
                        LevelMeter(
                            left = camera.audioLevelLeft,
                            right = camera.audioLevelRight,
                            modifier = Modifier.height(18.dp)
                        )
                        GlassChip("×${camera.audioGain.roundToInt()}", false) {
                            camera.cycleAudioGain()
                        }
                    }
                }
                if (camera.zoomShown) {
                    ZoomBar(
                        camera = camera,
                        lifecycleOwner = lifecycleOwner,
                        modifier = Modifier.padding(bottom = 5.dp)
                    )
                }
                if (camera.proOpen) {
                    ProStrip(
                        camera = camera,
                        lifecycleOwner = lifecycleOwner,
                        modifier = Modifier.padding(bottom = 5.dp)
                    )
                }
            ControlDock(
                modifier = Modifier.onGloballyPositioned { position ->
                    dockTop = position.boundsInRoot().top
                },
                streaming = camera.running,
                recording = camera.recording,
                grid = camera.grid,
                audio = camera.withAudio && !camera.muted,
                frontLens = camera.facing == CameraSelector.LENS_FACING_FRONT,
                quality = buildString {
                    append("${camera.height}p${camera.fps}")
                    if (camera.measuredFps >= 1f) {
                        append(" · ").append(camera.measuredFps.roundToInt()).append("fps")
                    }
                },
                frameLabel = if (camera.fullSensor) "4:3" else "16:9",
                zoomShown = camera.zoomShown,
                lensLabel = camera.lenses.getOrNull(camera.lensIndex)?.label.orEmpty(),
                showLens = camera.facing == CameraSelector.LENS_FACING_BACK &&
                    camera.lenses.size > 1,
                torch = camera.torch,
                showTorch = camera.torchAvailable &&
                    camera.facing == CameraSelector.LENS_FACING_BACK,
                onTorch = {
                    camera.torch = !camera.torch
                    camera.session.setTorch(camera.torch)
                },
                onRecord = { camera.toggleRecording() },
                onLens = { camera.cycleLens(lifecycleOwner) },
                onGrid = { camera.grid = !camera.grid },
                onStream = {
                    if (camera.running) camera.stop() else camera.start(lifecycleOwner)
                },
                onAudio = {
                    if (camera.running) {
                        camera.muted = !camera.muted
                        camera.session.setMuted(camera.muted)
                    } else {
                        camera.withAudio = !camera.withAudio
                        // Con la cámara en vista previa el chip apaga el micrófono.
                        camera.session.setAudioEnabled(camera.withAudio)
                        camera.saveTransmissionSettings()
                    }
                },
                onFlip = {
                    camera.facing = if (camera.facing == CameraSelector.LENS_FACING_BACK) {
                        CameraSelector.LENS_FACING_FRONT
                    } else {
                        CameraSelector.LENS_FACING_BACK
                    }
                    camera.restart(lifecycleOwner)
                },
                onFrame = { camera.setFrame(!camera.fullSensor, lifecycleOwner) },
                onZoom = { camera.zoomShown = !camera.zoomShown },
                onQuality = { camera.cycleQuality(lifecycleOwner) },
                // Solo oculta la interfaz: la emisión sigue activa.
                onHide = { chrome = false },
                proOpen = camera.proOpen,
                onPro = { camera.proOpen = !camera.proOpen }
            )
            }
        }
    }
}

/** Cabecera: marca ON a la izquierda (o el contador de grabación) y menú a la derecha. */
@Composable
private fun TopBar(
    modifier: Modifier = Modifier,
    recording: Boolean = false,
    recordSeconds: Int = 0,
    trailing: @Composable () -> Unit = {},
    onMenu: () -> Unit
) {
    Row(
        modifier
            .fillMaxWidth()
            .padding(horizontal = 12.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        if (recording) {
            RecordPill(seconds = recordSeconds)
        } else {
            OnWordmark()
        }
        Spacer(Modifier.weight(1f))
        trailing()
        Spacer(Modifier.width(10.dp))
        MenuButton(onMenu)
    }
}

/** Contador de grabación anclado en la esquina superior izquierda. */
@Composable
private fun RecordPill(seconds: Int) {
    val blink by rememberInfiniteTransition(label = "rec").animateFloat(
        initialValue = 0.25f,
        targetValue = 1f,
        animationSpec = infiniteRepeatable(tween(700), RepeatMode.Reverse),
        label = "recAlpha"
    )
    Row(
        Modifier
            .glassSurface(
                shape = RoundedCornerShape(50),
                tint = Color.Black,
                fillAlpha = 0.58f,
                strokeAlpha = 0.34f,
                elevation = 8
            )
            .padding(horizontal = 12.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Box(
            Modifier
                .size(10.dp)
                .clip(CircleShape)
                .background(Color(0xFFFF3B30).copy(alpha = blink))
        )
        Spacer(Modifier.width(8.dp))
        Text(
            "REC",
            fontSize = 11.sp,
            fontWeight = FontWeight.Black,
            letterSpacing = 0.6.sp,
            color = Color(0xFFFF6B60)
        )
        Spacer(Modifier.width(6.dp))
        Text(
            clockText(seconds),
            fontSize = 13.sp,
            fontWeight = FontWeight.SemiBold,
            color = Color.White
        )
    }
}

private fun clockText(seconds: Int): String {
    val safe = seconds.coerceAtLeast(0)
    return String.format("%02d:%02d", safe / 60, safe % 60)
}

/**
 * Tally fijo bajo la cabecera. Aparece solo cuando otro equipo está recibiendo
 * esta fuente ON y se queda encendido sin parpadeo ni halo animado.
 */
@Composable
private fun TallyBadge(active: Boolean, modifier: Modifier = Modifier) {
    if (!active) return
    val red = Color(0xFFFF3B30)
    Row(
        modifier
            .glassSurface(
                shape = RoundedCornerShape(50),
                tint = red,
                fillAlpha = 0.94f,
                strokeAlpha = 0.9f,
                elevation = 8
            )
            .padding(horizontal = 14.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Box(
            Modifier
                .size(8.dp)
                .background(Color.White, CircleShape)
        )
        Spacer(Modifier.width(8.dp))
        Text(
            "TALLY · fuente en uso",
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
            color = Color.White
        )
    }
}

@Composable
private fun OnWordmark() {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(
            "ON",
            fontSize = 22.sp,
            fontWeight = FontWeight.Black,
            letterSpacing = (-0.5).sp,
            color = Color.White
        )
        Box(
            Modifier
                .padding(start = 1.dp, bottom = 12.dp)
                .size(4.dp)
                .clip(CircleShape)
                .background(Color.White.copy(alpha = 0.85f))
        )
    }
}

@Composable
private fun MenuButton(onClick: () -> Unit) {
    Box(
        Modifier
            .size(44.dp)
            .glassSurface(
                shape = CircleShape,
                tint = Color.Black,
                fillAlpha = 0.45f,
                strokeAlpha = 0.32f,
                elevation = 10
            )
            .clickable { onClick() },
        contentAlignment = Alignment.Center
    ) {
        Canvas(Modifier.size(22.dp)) {
            val stroke = Stroke(width = 2.dp.toPx(), cap = StrokeCap.Round)
            val lineColor = Color.White.copy(alpha = 0.92f)
            for (i in 0..2) {
                val y = size.height * (0.22f + i * 0.28f)
                drawLine(lineColor, Offset(0f, y), Offset(size.width, y), strokeWidth = stroke.width, cap = StrokeCap.Round)
            }
        }
    }
}

/**
 * Barra de zoom del visor: las lentes del equipo si las expone por separado y,
 * si no, los saltos de aumento del sensor. El pellizco sigue funcionando.
 */
@Composable
private fun ZoomBar(
    camera: CameraUi,
    lifecycleOwner: LifecycleOwner,
    modifier: Modifier = Modifier
) {
    if (camera.facing != CameraSelector.LENS_FACING_BACK) return
    val lenses = camera.lenses
    val presets = camera.zoomPresets()
    val lensMode = lenses.size > 1
    if (!lensMode && presets.size < 2 && abs(camera.maxZoom - camera.minZoom) < 0.05f) return
    Column(
        modifier
            .widthIn(max = 560.dp)
            .fillMaxWidth()
            .glassSurface(
                shape = RoundedCornerShape(18.dp),
                tint = Color.Black,
                fillAlpha = 0.62f,
                strokeAlpha = 0.32f,
                elevation = 16
            )
            .padding(horizontal = 8.dp, vertical = 4.dp)
    ) {
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            Text("ZOOM", fontSize = 8.sp, color = OnGlass.Muted)
            Spacer(Modifier.width(7.dp))
            Row(
                Modifier
                    .weight(1f)
                    .horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(5.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                if (lensMode) {
                    lenses.forEachIndexed { index, lens ->
                        ZoomChip(lens.label, camera.lensIndex == index) {
                            camera.selectLens(index, lifecycleOwner)
                        }
                    }
                } else {
                    presets.forEach { preset ->
                        ZoomChip(zoomLabel(preset), abs(camera.zoom - preset) < 0.06f) {
                            camera.setZoomTo(preset)
                        }
                    }
                }
            }
            Spacer(Modifier.width(6.dp))
            Text(
                zoomLabel(camera.zoom),
                fontSize = 11.sp,
                fontWeight = FontWeight.SemiBold,
                color = OnGlass.BlueBright
            )
        }
        // Regla continua, como el dial de la cámara del sistema: permite
        // cualquier aumento entre el mínimo (gran angular) y el máximo.
        if (camera.maxZoom - camera.minZoom >= 0.05f) {
            Slider(
                value = camera.zoom.coerceIn(camera.minZoom, camera.maxZoom),
                onValueChange = { camera.setZoomTo(it) },
                valueRange = camera.minZoom..camera.maxZoom,
                colors = SliderDefaults.colors(
                    thumbColor = Color.White,
                    activeTrackColor = OnGlass.BlueBright,
                    inactiveTrackColor = Color.White.copy(alpha = 0.22f)
                ),
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 2.dp)
            )
        }
    }
}

/** Pastilla de una lente o de un aumento del visor. */
@Composable
private fun ZoomChip(label: String, selected: Boolean, onClick: () -> Unit) {
    Box(
        Modifier
            .clip(CircleShape)
            .background(
                if (selected) OnGlass.BlueBright.copy(alpha = 0.20f)
                else Color.White.copy(alpha = 0.10f)
            )
            .border(
                1.dp,
                if (selected) OnGlass.BlueBright.copy(alpha = 0.85f)
                else Color.White.copy(alpha = 0.22f),
                CircleShape
            )
            .clickable { onClick() }
            .padding(horizontal = 9.dp, vertical = 3.dp)
    ) {
        Text(
            label,
            fontSize = 10.sp,
            fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium,
            color = if (selected) OnGlass.BlueBright else Color.White.copy(alpha = 0.85f),
            maxLines = 1
        )
    }
}

/** Dock inferior con los controles de la emisión. */
@Composable
private fun ControlDock(
    modifier: Modifier = Modifier,
    streaming: Boolean,
    recording: Boolean,
    grid: Boolean,
    audio: Boolean,
    frontLens: Boolean,
    quality: String,
    frameLabel: String,
    zoomShown: Boolean,
    lensLabel: String,
    showLens: Boolean,
    torch: Boolean,
    showTorch: Boolean,
    onRecord: () -> Unit,
    onLens: () -> Unit,
    onTorch: () -> Unit,
    onGrid: () -> Unit,
    onStream: () -> Unit,
    onAudio: () -> Unit,
    onFlip: () -> Unit,
    onQuality: () -> Unit,
    onFrame: () -> Unit,
    onZoom: () -> Unit,
    onHide: () -> Unit,
    proOpen: Boolean,
    onPro: () -> Unit
) {
    // En landscape hay sitio de sobra: el dock se limita a un ancho cómodo y
    // reparte las acciones a partes iguales para que no queden apretadas.
    // En portrait no cabe todo, así que se mantiene desplazable en horizontal.
    BoxWithConstraints(
        modifier
            .widthIn(max = 600.dp)
            .fillMaxWidth()
            .glassSurface(
                shape = RoundedCornerShape(24.dp),
                tint = Color.Black,
                fillAlpha = 0.5f,
                strokeAlpha = 0.3f,
                elevation = 16
            )
            .padding(horizontal = 6.dp, vertical = 6.dp)
    ) {
        val wide = maxWidth >= 500.dp
        Row(
            Modifier
                .fillMaxWidth()
                .then(if (wide) Modifier else Modifier.horizontalScroll(rememberScrollState())),
            horizontalArrangement = Arrangement.spacedBy(2.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            DockItems(
                wide = wide,
                streaming = streaming,
                recording = recording,
                grid = grid,
                audio = audio,
                frontLens = frontLens,
                quality = quality,
                frameLabel = frameLabel,
                zoomShown = zoomShown,
                lensLabel = lensLabel,
                showLens = showLens,
                torch = torch,
                showTorch = showTorch,
                onRecord = onRecord,
                onLens = onLens,
                onTorch = onTorch,
                onGrid = onGrid,
                onStream = onStream,
                onAudio = onAudio,
                onFlip = onFlip,
                onQuality = onQuality,
                onFrame = onFrame,
                onZoom = onZoom,
                onHide = onHide,
                proOpen = proOpen,
                onPro = onPro
            )
        }
    }
}

/** Fila de acciones del dock; `wide` reparte el ancho disponible a partes iguales. */
@Composable
private fun RowScope.DockItems(
    wide: Boolean,
    streaming: Boolean,
    recording: Boolean,
    grid: Boolean,
    audio: Boolean,
    frontLens: Boolean,
    quality: String,
    frameLabel: String,
    zoomShown: Boolean,
    lensLabel: String,
    showLens: Boolean,
    torch: Boolean,
    showTorch: Boolean,
    onRecord: () -> Unit,
    onLens: () -> Unit,
    onTorch: () -> Unit,
    onGrid: () -> Unit,
    onStream: () -> Unit,
    onAudio: () -> Unit,
    onFlip: () -> Unit,
    onQuality: () -> Unit,
    onFrame: () -> Unit,
    onZoom: () -> Unit,
    onHide: () -> Unit,
    proOpen: Boolean,
    onPro: () -> Unit
) {
    val slot = if (wide) Modifier.weight(1f) else Modifier
    DockAction(DockIcon.GRID, "Grilla", grid, wide, slot, onGrid)
    StreamButton(streaming, wide, slot, onStream)
    RecordButton(recording, wide, slot, onRecord)
    DockAction(DockIcon.MIC, "Mic", audio, wide, slot, onAudio)
    if (showTorch) {
        DockAction(DockIcon.TORCH, "Linterna", torch, wide, slot, onTorch)
    }
    if (showLens) {
        DockAction(DockIcon.LENS, lensLabel, true, wide, slot, onLens)
    }
    DockAction(DockIcon.FLIP, if (frontLens) "Frontal" else "Girar", frontLens, wide, slot, onFlip)
    DockAction(DockIcon.QUALITY, quality, false, wide, slot, onQuality)
    DockAction(DockIcon.ASPECT, frameLabel, false, wide, slot, onFrame)
    DockAction(DockIcon.ZOOM, "Zoom", zoomShown, wide, slot, onZoom)
    DockAction(DockIcon.HIDE, "Ocultar", false, wide, slot, onHide)
    DockAction(DockIcon.SETTINGS, "Pro", proOpen, wide, slot, onPro)
}

/** Grabación local: punto rojo en reposo, cuadrado rojo mientras graba. */
@Composable
private fun RecordButton(
    recording: Boolean,
    wide: Boolean,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    Column(
        modifier
            .then(if (wide) Modifier else Modifier.width(60.dp))
            .clip(RoundedCornerShape(14.dp))
            .clickable { onClick() }
            .padding(vertical = 5.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Box(Modifier.size(if (wide) 24.dp else 22.dp), contentAlignment = Alignment.Center) {
            Canvas(Modifier.size(if (wide) 22.dp else 20.dp)) {
                val red = Color(0xFFFF3B30)
                if (recording) {
                    val side = size.minDimension * 0.62f
                    drawRoundRect(
                        color = red,
                        topLeft = Offset((size.width - side) / 2f, (size.height - side) / 2f),
                        size = Size(side, side),
                        cornerRadius = CornerRadius(3.dp.toPx())
                    )
                } else {
                    drawCircle(color = red, radius = size.minDimension / 2f)
                }
            }
        }
        Spacer(Modifier.height(3.dp))
        Text(
            if (recording) "Parar" else "Grabar",
            fontSize = if (wide) 10.sp else 9.sp,
            maxLines = 1,
            color = if (recording) Color(0xFFFF6B60) else Color.White.copy(alpha = 0.72f)
        )
    }
}

private enum class DockIcon { GRID, MIC, TORCH, LENS, FLIP, QUALITY, ASPECT, ZOOM, HIDE, SETTINGS, MEDIA }

@Composable
private fun DockAction(
    icon: DockIcon,
    label: String,
    active: Boolean,
    wide: Boolean,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    val tint = if (active) OnGlass.BlueBright else Color.White.copy(alpha = 0.86f)
    val iconSize = if (wide) 24.dp else 22.dp
    Column(
        modifier
            .then(if (wide) Modifier else Modifier.width(if (icon == DockIcon.QUALITY) 64.dp else 60.dp))
            .clip(RoundedCornerShape(14.dp))
            .clickable { onClick() }
            .padding(vertical = 5.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        if (icon == DockIcon.QUALITY) {
            Box(Modifier.size(iconSize), contentAlignment = Alignment.Center) {
                Text(
                    "FPS",
                    fontSize = if (wide) 8.sp else 7.sp,
                    fontWeight = FontWeight.Bold,
                    color = tint.copy(alpha = 0.9f)
                )
            }
        } else {
            Canvas(Modifier.size(iconSize)) { drawDockIcon(icon, tint) }
        }
        Spacer(Modifier.height(3.dp))
        Text(
            label,
            fontSize = if (wide) 10.sp else 9.sp,
            maxLines = 1,
            overflow = TextOverflow.Clip,
            color = if (active) OnGlass.BlueBright else Color.White.copy(alpha = 0.72f)
        )
    }
}

/** Botón central ON que inicia o detiene la emisión. */
@Composable
private fun StreamButton(
    streaming: Boolean,
    wide: Boolean,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    Column(
        modifier
            .then(if (wide) Modifier else Modifier.width(78.dp))
            .clip(RoundedCornerShape(16.dp))
            .clickable { onClick() }
            .padding(vertical = 2.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Box(
            Modifier
                .width(if (wide) 72.dp else 60.dp)
                .height(if (wide) 38.dp else 34.dp)
                .then(
                    if (streaming) Modifier.shadowGlassBlue(RoundedCornerShape(12.dp))
                    else Modifier
                )
                .clip(RoundedCornerShape(12.dp))
                .background(
                    if (streaming) {
                        Brush.verticalGradient(listOf(Color(0xFF79C8FF), Color(0xFF1D78DE)))
                    } else {
                        Brush.verticalGradient(
                            listOf(
                                Color.White.copy(alpha = 0.18f),
                                Color.White.copy(alpha = 0.06f)
                            )
                        )
                    }
                )
                .border(
                    1.dp,
                    if (streaming) OnGlass.BlueBright.copy(alpha = 0.9f)
                    else Color.White.copy(alpha = 0.28f),
                    RoundedCornerShape(12.dp)
                ),
            contentAlignment = Alignment.Center
        ) {
            Text(
                "ON",
                fontSize = 15.sp,
                fontWeight = FontWeight.Black,
                letterSpacing = (-0.5).sp,
                color = if (streaming) Color(0xFF03121F) else Color.White.copy(alpha = 0.9f)
            )
        }
        Spacer(Modifier.height(3.dp))
        Text(
            if (streaming) "Detener" else "Emitir",
            fontSize = if (wide) 10.sp else 9.sp,
            fontWeight = if (streaming) FontWeight.SemiBold else FontWeight.Normal,
            maxLines = 1,
            softWrap = false,
            color = if (streaming) OnGlass.BlueBright else Color.White.copy(alpha = 0.72f)
        )
    }
}

private fun DrawScope.drawDockIcon(icon: DockIcon, color: Color) {
    val w = size.width
    val h = size.height
    val stroke = Stroke(width = 1.8.dp.toPx(), cap = StrokeCap.Round)
    when (icon) {
        // Rayo: linterna del teléfono.
        DockIcon.TORCH -> {
            val bolt = Path().apply {
                moveTo(w * 0.60f, h * 0.06f)
                lineTo(w * 0.24f, h * 0.56f)
                lineTo(w * 0.46f, h * 0.56f)
                lineTo(w * 0.38f, h * 0.94f)
                lineTo(w * 0.78f, h * 0.42f)
                lineTo(w * 0.55f, h * 0.42f)
                close()
            }
            drawPath(bolt, color)
        }

        DockIcon.LENS -> {
            drawCircle(
                color = color,
                radius = w * 0.36f,
                center = Offset(w * 0.5f, h * 0.5f),
                style = stroke
            )
            drawCircle(
                color = color,
                radius = w * 0.15f,
                center = Offset(w * 0.5f, h * 0.5f),
                style = stroke
            )
            drawCircle(color, radius = 1.6.dp.toPx(), center = Offset(w * 0.5f, h * 0.5f))
        }

        DockIcon.GRID -> {
            drawRoundRect(
                color = color,
                topLeft = Offset(w * 0.16f, h * 0.16f),
                size = Size(w * 0.68f, h * 0.68f),
                cornerRadius = CornerRadius(w * 0.08f),
                style = stroke
            )
            for (i in 1..2) {
                val x = w * (0.16f + 0.68f * i / 3f)
                val y = h * (0.16f + 0.68f * i / 3f)
                drawLine(color, Offset(x, h * 0.16f), Offset(x, h * 0.84f), strokeWidth = stroke.width)
                drawLine(color, Offset(w * 0.16f, y), Offset(w * 0.84f, y), strokeWidth = stroke.width)
            }
        }

        DockIcon.MIC -> {
            drawRoundRect(
                color = color,
                topLeft = Offset(w * 0.38f, h * 0.1f),
                size = Size(w * 0.24f, h * 0.42f),
                cornerRadius = CornerRadius(w * 0.12f),
                style = stroke
            )
            drawArc(
                color = color,
                startAngle = 0f,
                sweepAngle = 180f,
                useCenter = false,
                topLeft = Offset(w * 0.26f, h * 0.3f),
                size = Size(w * 0.48f, h * 0.4f),
                style = stroke
            )
            drawLine(color, Offset(w * 0.5f, h * 0.7f), Offset(w * 0.5f, h * 0.88f), strokeWidth = stroke.width)
            drawLine(color, Offset(w * 0.36f, h * 0.88f), Offset(w * 0.64f, h * 0.88f), strokeWidth = stroke.width)
        }

        // Dos flechas en sentidos opuestos: cambiar de cámara.
        DockIcon.FLIP -> {
            drawLine(color, Offset(w * 0.84f, h * 0.3f), Offset(w * 0.24f, h * 0.3f), strokeWidth = stroke.width, cap = StrokeCap.Round)
            drawLine(color, Offset(w * 0.24f, h * 0.3f), Offset(w * 0.42f, h * 0.14f), strokeWidth = stroke.width, cap = StrokeCap.Round)
            drawLine(color, Offset(w * 0.24f, h * 0.3f), Offset(w * 0.42f, h * 0.46f), strokeWidth = stroke.width, cap = StrokeCap.Round)
            drawLine(color, Offset(w * 0.16f, h * 0.7f), Offset(w * 0.76f, h * 0.7f), strokeWidth = stroke.width, cap = StrokeCap.Round)
            drawLine(color, Offset(w * 0.76f, h * 0.7f), Offset(w * 0.58f, h * 0.54f), strokeWidth = stroke.width, cap = StrokeCap.Round)
            drawLine(color, Offset(w * 0.76f, h * 0.7f), Offset(w * 0.58f, h * 0.86f), strokeWidth = stroke.width, cap = StrokeCap.Round)
        }

        DockIcon.QUALITY -> Unit

        // Marco 16:9 y, dentro, la zona 4:3: encuadre de la fuente.
        DockIcon.ASPECT -> {
            drawRect(
                color.copy(alpha = 0.5f),
                topLeft = Offset(w * 0.05f, h * 0.24f),
                size = Size(w * 0.9f, h * 0.52f),
                style = Stroke(width = stroke.width)
            )
            drawRect(
                color,
                topLeft = Offset(w * 0.22f, h * 0.24f),
                size = Size(w * 0.56f, h * 0.52f),
                style = Stroke(width = stroke.width)
            )
        }

        // Lupa con el signo +: barra de zoom del visor.
        DockIcon.ZOOM -> {
            drawCircle(
                color,
                radius = w * 0.28f,
                center = Offset(w * 0.42f, h * 0.42f),
                style = Stroke(width = stroke.width)
            )
            drawLine(
                color,
                Offset(w * 0.63f, h * 0.63f),
                Offset(w * 0.9f, h * 0.9f),
                strokeWidth = stroke.width,
                cap = StrokeCap.Round
            )
            drawLine(
                color,
                Offset(w * 0.26f, h * 0.42f),
                Offset(w * 0.58f, h * 0.42f),
                strokeWidth = stroke.width,
                cap = StrokeCap.Round
            )
            drawLine(
                color,
                Offset(w * 0.42f, h * 0.26f),
                Offset(w * 0.42f, h * 0.58f),
                strokeWidth = stroke.width,
                cap = StrokeCap.Round
            )
        }

        DockIcon.SETTINGS -> {
            for (i in 0..2) {
                val y = h * (0.25f + i * 0.25f)
                drawLine(color, Offset(w * 0.12f, y), Offset(w * 0.88f, y), strokeWidth = stroke.width)
                val knobX = w * (if (i == 0) 0.35f else if (i == 1) 0.68f else 0.46f)
                drawCircle(color, radius = 2.6.dp.toPx(), center = Offset(knobX, y))
            }
        }

        // Triángulo de reproducción: menú multimedia.
        DockIcon.MEDIA -> {
            val play = Path().apply {
                moveTo(w * 0.32f, h * 0.16f)
                lineTo(w * 0.82f, h * 0.5f)
                lineTo(w * 0.32f, h * 0.84f)
                close()
            }
            drawPath(play, color)
        }

        DockIcon.HIDE -> {
            drawOval(
                color = color,
                topLeft = Offset(w * 0.1f, h * 0.3f),
                size = Size(w * 0.8f, h * 0.4f),
                style = stroke
            )
            drawCircle(color, radius = w * 0.11f, center = Offset(w * 0.5f, h * 0.5f))
            drawLine(color, Offset(w * 0.18f, h * 0.84f), Offset(w * 0.82f, h * 0.16f), strokeWidth = stroke.width)
        }
    }
}

// ------------------------------------------------------------ controles pro --

/**
 * Presets de balance de blancos, de cálido a frío. Son los modos que ofrece
 * Camera2: no hay valores intermedios reales, así que se usan todos los que
 * tienen efecto para que la regla tenga el máximo recorrido posible.
 * El Kelvin es la temperatura aproximada de cada preset.
 */
private val wbPresets = listOf(
    "Auto" to CaptureRequest.CONTROL_AWB_MODE_AUTO,
    "2850K" to CaptureRequest.CONTROL_AWB_MODE_INCANDESCENT,
    "2950K" to CaptureRequest.CONTROL_AWB_MODE_WARM_FLUORESCENT,
    "3800K" to CaptureRequest.CONTROL_AWB_MODE_FLUORESCENT,
    "5500K" to CaptureRequest.CONTROL_AWB_MODE_DAYLIGHT,
    "6500K" to CaptureRequest.CONTROL_AWB_MODE_CLOUDY_DAYLIGHT,
    "7000K" to CaptureRequest.CONTROL_AWB_MODE_TWILIGHT,
    "7500K" to CaptureRequest.CONTROL_AWB_MODE_SHADE
)

/** Marcas de la regla de foco manual: 0 = infinito, el resto hacia el mínimo. */
private const val focusSteps = 41

/** Parámetros que se eligen desde la tira y se ajustan con la regla. */
private enum class ProParam(val label: String) {
    EV("EV"),
    SHUTTER("s"),
    ISO("ISO"),
    WB("WB"),
    FOCUS("F")
}

private val proParams =
    listOf(ProParam.EV, ProParam.SHUTTER, ProParam.ISO, ProParam.WB, ProParam.FOCUS)

/**
 * Tira pro del visor: los cinco parámetros siempre a la vista y, debajo, una
 * regla con marcas para ajustarlos con precisión mientras se emite.
 */
@Composable
private fun ProStrip(
    camera: CameraUi,
    lifecycleOwner: LifecycleOwner,
    modifier: Modifier = Modifier
) {
    Column(
        modifier
            .widthIn(max = 560.dp)
            .fillMaxWidth()
            .glassSurface(
                shape = RoundedCornerShape(20.dp),
                tint = Color.Black,
                fillAlpha = 0.66f,
                strokeAlpha = 0.34f,
                elevation = 18
            )
            .padding(horizontal = 10.dp, vertical = 5.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        // Botón ON de la sección pro: pastilla de vidrio azul sobre el obturador.
        Row(
            Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            OnProPill(
                running = camera.running,
                onToggle = {
                    if (camera.running) camera.stop() else camera.start(lifecycleOwner)
                }
            )
        }
        Row(
            Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(2.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            proParams.forEach { param ->
                ProCell(
                    label = param.label,
                    value = camera.proValue(param),
                    auto = camera.proAuto(param),
                    selected = camera.proParam == param,
                    modifier = Modifier.weight(1f)
                ) { camera.proParam = param }
            }
        }
        Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
            AutoButton { camera.resetProParam() }
            Spacer(Modifier.width(8.dp))
            Column(Modifier.weight(1f)) {
                ProRuler(
                    index = camera.proIndex().coerceIn(0, (camera.proCount() - 1).coerceAtLeast(0)),
                    count = camera.proCount(),
                    labelFor = { camera.proTickLabel(it) },
                    onChange = { camera.setProIndex(it) },
                    modifier = Modifier.fillMaxWidth()
                )
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    Text(camera.proMin(), fontSize = 8.sp, color = OnGlass.Muted)
                    Text(camera.proMax(), fontSize = 8.sp, color = OnGlass.Muted)
                }
            }
        }
    }
}

/** Pastilla azul de vidrio: abre o cierra la emisión ON desde la tira pro. */
@Composable
private fun OnProPill(running: Boolean, onToggle: () -> Unit) {
    val shape = RoundedCornerShape(50)
    Row(
        Modifier
            .clip(shape)
            .background(
                if (running) {
                    Brush.horizontalGradient(
                        listOf(OnGlass.Blue, Color(0xFF0A4FB0))
                    )
                } else {
                    Brush.horizontalGradient(
                        listOf(
                            OnGlass.Blue.copy(alpha = 0.26f),
                            OnGlass.Blue.copy(alpha = 0.10f)
                        )
                    )
                }
            )
            .border(
                1.dp,
                if (running) OnGlass.BlueBright else OnGlass.Blue.copy(alpha = 0.55f),
                shape
            )
            .clickable { onToggle() }
            .padding(horizontal = 14.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(7.dp)
    ) {
        Box(
            Modifier
                .size(7.dp)
                .clip(CircleShape)
                .background(if (running) Color.White else OnGlass.BlueBright)
        )
        Text(
            if (running) "ON · EN VIVO" else "ON · EMITIR",
            fontSize = 10.sp,
            fontWeight = FontWeight.SemiBold,
            letterSpacing = 0.4.sp,
            color = Color.White
        )
    }
}

@Composable
private fun ProCell(
    label: String,
    value: String,
    auto: Boolean,
    selected: Boolean,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    Column(
        modifier
            .clip(RoundedCornerShape(10.dp))
            .clickable { onClick() }
            .padding(vertical = 1.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Text(label, fontSize = 8.sp, color = OnGlass.Muted)
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                value,
                fontSize = 12.sp,
                fontWeight = if (selected) FontWeight.Bold else FontWeight.Medium,
                color = if (selected) OnGlass.BlueBright else Color.White.copy(alpha = 0.9f),
                maxLines = 1
            )
            // Insignia de automático, como el «A» de la cámara del sistema.
            if (auto) {
                Spacer(Modifier.width(2.dp))
                Text(
                    "A",
                    fontSize = 7.sp,
                    fontWeight = FontWeight.Bold,
                    color = Color.White.copy(alpha = 0.55f)
                )
            }
        }
    }
}

/** Botón «A» que devuelve el parámetro elegido a automático. */
@Composable
private fun AutoButton(onClick: () -> Unit) {
    Box(
        Modifier
            .size(26.dp)
            .glassSurface(
                shape = CircleShape,
                tint = Color.White,
                fillAlpha = 0.12f,
                strokeAlpha = 0.24f,
                elevation = 0
            )
            .clickable { onClick() },
        contentAlignment = Alignment.Center
    ) {
        Text(
            "A",
            fontSize = 12.sp,
            fontWeight = FontWeight.Bold,
            color = OnGlass.BlueBright
        )
    }
}

/** Regla de precisión: la marca seleccionada queda centrada bajo la aguja. */
@Composable
private fun ProRuler(
    index: Int,
    count: Int,
    labelFor: (Int) -> String?,
    onChange: (Int) -> Unit,
    modifier: Modifier = Modifier
) {
    val latestIndex by rememberUpdatedState(index)
    val latestOnChange by rememberUpdatedState(onChange)
    var dragAccum by remember { mutableFloatStateOf(0f) }
    val density = LocalDensity.current
    val tickDp = 16.dp

    BoxWithConstraints(modifier.height(46.dp)) {
        val tickPx = with(density) { tickDp.toPx() }
        val widthPx = constraints.maxWidth.toFloat()
        val cx = widthPx / 2f
        val slots = (widthPx / tickPx / 2f).toInt() + 1

        Canvas(
            Modifier
                .fillMaxSize()
                .pointerInput(count) {
                    detectTapGestures { position ->
                        val tick = tickDp.toPx()
                        val delta = ((position.x - size.width / 2f) / tick).roundToInt()
                        latestOnChange((latestIndex + delta).coerceIn(0, count - 1))
                    }
                }
                .pointerInput(count) {
                    detectHorizontalDragGestures { change, dragAmount ->
                        change.consume()
                        val tick = tickDp.toPx()
                        dragAccum += dragAmount
                        val steps = (dragAccum / tick).toInt()
                        if (steps != 0) {
                            dragAccum -= steps * tick
                            latestOnChange((latestIndex - steps).coerceIn(0, count - 1))
                        }
                    }
                }
        ) {
            val top = 13.dp.toPx()
            for (i in (index - slots)..(index + slots)) {
                if (i < 0 || i >= count) continue
                val x = cx + (i - index) * tickPx
                if (x < 0f || x > size.width) continue
                val major = i % 5 == 0
                val lineHeight = if (major) 11.dp.toPx() else 6.dp.toPx()
                drawLine(
                    color = when {
                        i == index -> OnGlass.BlueBright
                        major -> Color.White.copy(alpha = 0.55f)
                        else -> Color.White.copy(alpha = 0.28f)
                    },
                    start = Offset(x, size.height - lineHeight),
                    end = Offset(x, size.height),
                    strokeWidth = if (i == index) 2.dp.toPx() else 1.dp.toPx()
                )
            }
            drawLine(
                color = OnGlass.Blue.copy(alpha = 0.9f),
                start = Offset(cx, top),
                end = Offset(cx, size.height - 15.dp.toPx()),
                strokeWidth = 2.dp.toPx()
            )
        }

        // Rótulos de la regla (en EV: -4, -2, 0, +2, +4).
        val labelWidth = 40.dp
        for (i in (index - slots)..(index + slots)) {
            if (i < 0 || i >= count) continue
            val text = labelFor(i) ?: continue
            val x = cx + (i - index) * tickPx
            val half = with(density) { labelWidth.toPx() } / 2f
            if (x - half < 0f || x + half > widthPx) continue
            Text(
                text,
                fontSize = 8.sp,
                maxLines = 1,
                textAlign = TextAlign.Center,
                color = if (i == index) OnGlass.BlueBright else OnGlass.Muted,
                modifier = Modifier
                    .width(labelWidth)
                    .offset { IntOffset((x - half).roundToInt(), 0) }
            )
        }
    }
}

/** Zoom vertical de la izquierda, como el control de la app oficial. */
@Composable
private fun VerticalZoom(
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    modifier: Modifier = Modifier,
    onChange: (Float) -> Unit
) {
    val span = (range.endInclusive - range.start).takeIf { it > 0f } ?: 1f
    val progress = ((value - range.start) / span).coerceIn(0f, 1f)

    Column(
        modifier
            .width(44.dp)
            .glassSurface(
                shape = RoundedCornerShape(50),
                tint = Color.Black,
                fillAlpha = 0.42f,
                strokeAlpha = 0.3f,
                elevation = 12
            )
            .padding(vertical = 10.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Text(
            "+",
            fontSize = 16.sp,
            color = Color.White.copy(alpha = 0.85f)
        )
        Box(
            Modifier
                .weight(1f)
                .width(26.dp)
                .padding(vertical = 8.dp)
                .pointerInput(range) {
                    fun apply(y: Float) {
                        val p = (1f - (y / size.height)).coerceIn(0f, 1f)
                        onChange(range.start + p * span)
                    }
                    detectDragGestures(
                        onDragStart = { apply(it.y) },
                        onDrag = { change, _ -> apply(change.position.y) }
                    )
                }
        ) {
            Canvas(Modifier.fillMaxSize()) {
                val cx = size.width / 2f
                drawRoundRect(
                    color = Color.White.copy(alpha = 0.16f),
                    topLeft = Offset(cx - 2.dp.toPx(), 0f),
                    size = Size(4.dp.toPx(), size.height),
                    cornerRadius = CornerRadius(2.dp.toPx())
                )
                val thumbY = (1f - progress) * size.height
                drawRoundRect(
                    color = OnGlass.Blue,
                    topLeft = Offset(cx - 2.dp.toPx(), thumbY),
                    size = Size(4.dp.toPx(), (size.height - thumbY).coerceAtLeast(0f)),
                    cornerRadius = CornerRadius(2.dp.toPx())
                )
                drawCircle(OnGlass.BlueBright, radius = 7.dp.toPx(), center = Offset(cx, thumbY))
                drawCircle(Color.White, radius = 3.dp.toPx(), center = Offset(cx, thumbY))
            }
        }
        Text(
            "−",
            fontSize = 16.sp,
            color = Color.White.copy(alpha = 0.85f)
        )
    }
}

// ------------------------------------------------------------ launcher -----

/** Icono de una tarjeta del launcher, dibujado en Canvas (sin assets). */
private enum class ToolGlyph { CAMERA, MONITOR, SCREEN, AUDIO, MEDIA, USB, ROUTER }

private data class ToolEntry(
    val title: String,
    val subtitle: String,
    val glyph: ToolGlyph,
    val accent: Color,
    val screen: Screen
)

// Acentos por herramienta: sirven para reconocer la tarjeta de un vistazo, sin
// competir con los estados de tally (verde/rojo se reservan a señal y al aire).
private val ToolBlue = Color(0xFF3E9BFF)
private val ToolGreen = Color(0xFF54E0A1)
private val ToolAmber = Color(0xFFFFC56B)
private val ToolCyan = Color(0xFF55D8EF)
private val ToolViolet = Color(0xFFB79BFF)
private val ToolRose = Color(0xFFFF9F6B)
private val ToolMint = Color(0xFF6FE3C4)

/** Las herramientas de la suite, en el orden de la documentación de ON. */
private val toolEntries = listOf(
    ToolEntry(
        "Cámara ON",
        "El teléfono como fuente de video y audio por la red",
        ToolGlyph.CAMERA, ToolBlue, Screen.CAMERA
    ),
    ToolEntry(
        "Monitor ON",
        "Ver y escuchar cualquier fuente de la red",
        ToolGlyph.MONITOR, ToolGreen, Screen.MONITOR
    ),
    ToolEntry(
        "Screencast ON",
        "Compartir la pantalla con el audio del sistema",
        ToolGlyph.SCREEN, ToolAmber, Screen.SCREEN
    ),
    ToolEntry(
        "Audio ON",
        "Micrófono o archivo como fuente de solo audio",
        ToolGlyph.AUDIO, ToolCyan, Screen.AUDIO
    ),
    ToolEntry(
        "Multimedia ON",
        "Videos, fotos y listas emitidas por ON",
        ToolGlyph.MEDIA, ToolViolet, Screen.MULTIMEDIA
    ),
    ToolEntry(
        "Cámara UVC ON",
        "Una capturadora USB como fuente ON",
        ToolGlyph.USB, ToolRose, Screen.UVC
    ),
    ToolEntry(
        "Router ON",
        "Cada fuente de la red sale con el nombre que elijas",
        ToolGlyph.ROUTER, ToolMint, Screen.ROUTER
    )
)

/** Pantalla de inicio: las tarjetas de las seis herramientas. */
@Composable
private fun ToolsHome(onOpen: (Screen) -> Unit, onMenu: () -> Unit) {
    Column(Modifier.fillMaxSize()) {
        TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Herramientas",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )

        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 14.dp)
                .padding(bottom = 18.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Text(
                "ON For Android",
                fontSize = 24.sp,
                fontWeight = FontWeight.Bold,
                color = OnGlass.Text
            )
            Text(
                "Emitir, monitorear y capturar sobre la misma red, sin cables ni capturadoras.",
                fontSize = 13.sp,
                color = OnGlass.Muted,
                lineHeight = 18.sp
            )

            toolEntries.chunked(2).forEach { pair ->
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    pair.forEach { entry ->
                        ToolTile(entry, Modifier.weight(1f)) { onOpen(entry.screen) }
                    }
                    if (pair.size == 1) Spacer(Modifier.weight(1f))
                }
            }

            Text(
                "Open Media Transport (ON) es un protocolo abierto bajo licencia MIT. " +
                    "Esta app no está afiliada al proyecto Open Media Transport.",
                fontSize = 11.sp,
                color = OnGlass.Muted.copy(alpha = 0.75f),
                modifier = Modifier.padding(top = 6.dp)
            )
        }
    }
}

/** Tarjeta de una herramienta: icono con acento, nombre y para qué sirve. */
@Composable
private fun ToolTile(entry: ToolEntry, modifier: Modifier = Modifier, onClick: () -> Unit) {
    Column(
        modifier
            .heightIn(min = 136.dp)
            .glassSurface(
                shape = RoundedCornerShape(20.dp),
                tint = entry.accent,
                fillAlpha = 0.10f,
                strokeAlpha = 0.30f,
                elevation = 8
            )
            .clickable { onClick() }
            .padding(14.dp)
    ) {
        Box(
            Modifier
                .size(38.dp)
                .clip(RoundedCornerShape(12.dp))
                .background(entry.accent.copy(alpha = 0.16f))
                .border(
                    1.dp,
                    entry.accent.copy(alpha = 0.38f),
                    RoundedCornerShape(12.dp)
                ),
            contentAlignment = Alignment.Center
        ) {
            Canvas(Modifier.size(20.dp)) { drawToolGlyph(entry.glyph, entry.accent) }
        }
        Spacer(Modifier.height(10.dp))
        Text(
            entry.title,
            fontSize = 14.sp,
            fontWeight = FontWeight.SemiBold,
            color = OnGlass.Text,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis
        )
        Spacer(Modifier.height(3.dp))
        Text(
            entry.subtitle,
            fontSize = 11.5.sp,
            lineHeight = 15.sp,
            color = OnGlass.Muted,
            maxLines = 3,
            overflow = TextOverflow.Ellipsis
        )
    }
}

/** Glifos de línea de las tarjetas. Todo se dibuja: la app no lleva iconos extra. */
private fun DrawScope.drawToolGlyph(glyph: ToolGlyph, color: Color) {
    val w = size.width
    val h = size.height
    val line = Stroke(width = (w * 0.09f).coerceAtLeast(1.2f), cap = StrokeCap.Round)
    val thin = Stroke(width = (w * 0.07f).coerceAtLeast(1f), cap = StrokeCap.Round)
    when (glyph) {
        ToolGlyph.CAMERA -> {
            drawRoundRect(
                color = color,
                topLeft = Offset(w * 0.04f, h * 0.20f),
                size = Size(w * 0.92f, h * 0.58f),
                cornerRadius = CornerRadius(w * 0.14f),
                style = line
            )
            drawCircle(color, radius = w * 0.15f, center = Offset(w * 0.5f, h * 0.49f), style = line)
            drawLine(
                color,
                Offset(w * 0.24f, h * 0.90f),
                Offset(w * 0.76f, h * 0.90f),
                strokeWidth = line.width,
                cap = StrokeCap.Round
            )
        }
        ToolGlyph.MONITOR -> {
            drawRoundRect(
                color = color,
                topLeft = Offset(w * 0.04f, h * 0.12f),
                size = Size(w * 0.92f, h * 0.62f),
                cornerRadius = CornerRadius(w * 0.10f),
                style = line
            )
            drawLine(
                color,
                Offset(w * 0.5f, h * 0.74f),
                Offset(w * 0.5f, h * 0.90f),
                strokeWidth = line.width,
                cap = StrokeCap.Round
            )
            drawLine(
                color,
                Offset(w * 0.28f, h * 0.92f),
                Offset(w * 0.72f, h * 0.92f),
                strokeWidth = line.width,
                cap = StrokeCap.Round
            )
        }
        ToolGlyph.SCREEN -> {
            drawRoundRect(
                color = color,
                topLeft = Offset(w * 0.06f, h * 0.10f),
                size = Size(w * 0.88f, h * 0.72f),
                cornerRadius = CornerRadius(w * 0.10f),
                style = line
            )
            drawLine(
                color,
                Offset(w * 0.36f, h * 0.46f),
                Offset(w * 0.64f, h * 0.46f),
                strokeWidth = thin.width,
                cap = StrokeCap.Round
            )
            drawLine(
                color,
                Offset(w * 0.5f, h * 0.30f),
                Offset(w * 0.5f, h * 0.62f),
                strokeWidth = thin.width,
                cap = StrokeCap.Round
            )
        }
        ToolGlyph.AUDIO -> {
            val bars = listOf(0.42f, 0.72f, 0.98f, 0.64f)
            bars.forEachIndexed { index, height ->
                val x = w * (0.18f + index * 0.22f)
                drawLine(
                    color,
                    Offset(x, h * 0.5f - h * height * 0.34f),
                    Offset(x, h * 0.5f + h * height * 0.34f),
                    strokeWidth = thin.width,
                    cap = StrokeCap.Round
                )
            }
        }
        ToolGlyph.MEDIA -> {
            drawRoundRect(
                color = color,
                topLeft = Offset(w * 0.06f, h * 0.14f),
                size = Size(w * 0.88f, h * 0.72f),
                cornerRadius = CornerRadius(w * 0.12f),
                style = line
            )
            val play = Path().apply {
                moveTo(w * 0.42f, h * 0.34f)
                lineTo(w * 0.42f, h * 0.66f)
                lineTo(w * 0.66f, h * 0.5f)
                close()
            }
            drawPath(play, color)
        }
        ToolGlyph.USB -> {
            drawRoundRect(
                color = color,
                topLeft = Offset(w * 0.30f, h * 0.52f),
                size = Size(w * 0.40f, h * 0.34f),
                cornerRadius = CornerRadius(w * 0.08f),
                style = line
            )
            drawLine(
                color,
                Offset(w * 0.40f, h * 0.52f),
                Offset(w * 0.40f, h * 0.34f),
                strokeWidth = thin.width,
                cap = StrokeCap.Round
            )
            drawLine(
                color,
                Offset(w * 0.60f, h * 0.52f),
                Offset(w * 0.60f, h * 0.34f),
                strokeWidth = thin.width,
                cap = StrokeCap.Round
            )
            drawLine(
                color,
                Offset(w * 0.30f, h * 0.20f),
                Offset(w * 0.70f, h * 0.20f),
                strokeWidth = line.width,
                cap = StrokeCap.Round
            )
            drawLine(
                color,
                Offset(w * 0.50f, h * 0.86f),
                Offset(w * 0.50f, h * 0.96f),
                strokeWidth = thin.width,
                cap = StrokeCap.Round
            )
        }
        ToolGlyph.ROUTER -> {
            drawCircle(
                color,
                radius = w * 0.11f,
                center = Offset(w * 0.20f, h * 0.50f),
                style = line
            )
            drawCircle(
                color,
                radius = w * 0.11f,
                center = Offset(w * 0.80f, h * 0.24f),
                style = line
            )
            drawCircle(
                color,
                radius = w * 0.11f,
                center = Offset(w * 0.80f, h * 0.76f),
                style = line
            )
            drawLine(
                color,
                Offset(w * 0.30f, h * 0.44f),
                Offset(w * 0.70f, h * 0.30f),
                strokeWidth = thin.width,
                cap = StrokeCap.Round
            )
            drawLine(
                color,
                Offset(w * 0.30f, h * 0.56f),
                Offset(w * 0.70f, h * 0.70f),
                strokeWidth = thin.width,
                cap = StrokeCap.Round
            )
        }
    }
}

// ------------------------------------------------------------------ menú ----

@Composable
private fun MenuSheet(
    screen: Screen,
    version: String,
    onSelect: (Screen) -> Unit
) {
    ModalDrawerSheet(
        modifier = Modifier.width(300.dp),
        drawerShape = RoundedCornerShape(topEnd = 28.dp, bottomEnd = 28.dp),
        drawerContainerColor = Color(0xFF080D14).copy(alpha = 0.98f),
        drawerContentColor = OnGlass.Text
    ) {
        Column(
            Modifier
                .fillMaxSize()
                .windowInsetsPadding(WindowInsets.safeDrawing)
                .padding(horizontal = 16.dp, vertical = 20.dp)
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                OnWordmark()
                Spacer(Modifier.width(10.dp))
                Column {
                    Text(
                        "ON For Android",
                        style = MaterialTheme.typography.titleMedium,
                        color = OnGlass.Text
                    )
                    Text(
                        if (version.isBlank()) "Herramientas ON" else "ON $version",
                        style = MaterialTheme.typography.labelSmall,
                        color = OnGlass.Muted
                    )
                }
            }

            Spacer(Modifier.height(18.dp))
            HorizontalDivider(color = Color.White.copy(alpha = 0.1f))
            Spacer(Modifier.height(12.dp))

            Column(
                Modifier
                    .weight(1f)
                    .fillMaxWidth()
                    .verticalScroll(rememberScrollState())
            ) {
                MenuEntry(
                    icon = DockIcon.GRID,
                    title = "Inicio",
                    subtitle = "Las herramientas de la suite",
                    selected = screen == Screen.HOME
                ) { onSelect(Screen.HOME) }
                MenuEntry(
                    icon = DockIcon.HIDE,
                    title = "Monitor ON",
                    subtitle = "Ver las fuentes ON de la red",
                    selected = screen == Screen.MONITOR
                ) { onSelect(Screen.MONITOR) }
                MenuEntry(
                    icon = DockIcon.MIC,
                    title = "Cámara",
                    subtitle = "Transmitir la cámara como fuente ON",
                    selected = screen == Screen.CAMERA
                ) { onSelect(Screen.CAMERA) }
                MenuEntry(
                    icon = DockIcon.SETTINGS,
                    title = "Ajustes ON",
                    subtitle = "Nombre, calidad y audio de la emisión",
                    selected = screen == Screen.SETTINGS
                ) { onSelect(Screen.SETTINGS) }
                MenuEntry(
                    icon = DockIcon.GRID,
                    title = "Pantalla",
                    subtitle = "Compartir la pantalla con audio del sistema",
                    selected = screen == Screen.SCREEN
                ) { onSelect(Screen.SCREEN) }
                MenuEntry(
                    icon = DockIcon.MEDIA,
                    title = "Multimedia",
                    subtitle = "Archivos por ON y cámaras USB",
                    selected = screen == Screen.MULTIMEDIA
                ) { onSelect(Screen.MULTIMEDIA) }
                MenuEntry(
                    icon = DockIcon.MIC,
                    title = "Audio",
                    subtitle = "Micrófono o archivo como fuente de audio",
                    selected = screen == Screen.AUDIO
                ) { onSelect(Screen.AUDIO) }
                MenuEntry(
                    icon = DockIcon.GRID,
                    title = "Router",
                    subtitle = "Reemitir fuentes ON con otro nombre",
                    selected = screen == Screen.ROUTER
                ) { onSelect(Screen.ROUTER) }
                MenuEntry(
                    icon = DockIcon.SETTINGS,
                    title = "Descubrimiento",
                    subtitle = "IPs extra y servidor ON Discovery",
                    selected = screen == Screen.DISCOVERY
                ) { onSelect(Screen.DISCOVERY) }
                MenuEntry(
                    icon = DockIcon.MEDIA,
                    title = "Captura UVC",
                    subtitle = "Cámara USB como fuente ON",
                    selected = screen == Screen.UVC
                ) { onSelect(Screen.UVC) }
            }
            HorizontalDivider(color = Color.White.copy(alpha = 0.08f))
            Spacer(Modifier.height(10.dp))
            Text(
                "ON: protocolo abierto de Open Media Transport (MIT).",
                style = MaterialTheme.typography.labelSmall,
                color = OnGlass.Muted.copy(alpha = 0.8f)
            )
        }
    }
}

@Composable
private fun MenuEntry(
    icon: DockIcon,
    title: String,
    subtitle: String,
    selected: Boolean,
    onClick: () -> Unit
) {
    val shape = RoundedCornerShape(18.dp)
    Row(
        Modifier
            .fillMaxWidth()
            .padding(vertical = 3.dp)
            .clip(shape)
            .background(
                if (selected) OnGlass.Blue.copy(alpha = 0.16f)
                else Color.Transparent
            )
            .border(
                1.dp,
                if (selected) OnGlass.Blue.copy(alpha = 0.45f) else Color.Transparent,
                shape
            )
            .clickable { onClick() }
            .padding(horizontal = 12.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Box(
            Modifier
                .size(38.dp)
                .glassSurface(
                    shape = RoundedCornerShape(12.dp),
                    tint = Color.White,
                    fillAlpha = if (selected) 0.2f else 0.1f,
                    strokeAlpha = 0.16f,
                    elevation = 0
                ),
            contentAlignment = Alignment.Center
        ) {
            Canvas(Modifier.size(20.dp)) {
                drawDockIcon(icon, if (selected) OnGlass.BlueBright else Color.White.copy(alpha = 0.8f))
            }
        }
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f)) {
            Text(
                title,
                style = MaterialTheme.typography.bodyLarge,
                fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Medium,
                color = if (selected) OnGlass.BlueBright else OnGlass.Text
            )
            Text(
                subtitle,
                style = MaterialTheme.typography.labelSmall,
                color = OnGlass.Muted,
                maxLines = 2
            )
        }
    }
}

// --------------------------------------------------------------- componentes --

@Composable
private fun GlassPanel(
    title: String? = null,
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit
) {
    Column(
        modifier
            .fillMaxWidth()
            .glassSurface()
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(10.dp)
    ) {
        if (title != null) {
            Text(
                title,
                style = MaterialTheme.typography.labelLarge,
                color = OnGlass.BlueBright
            )
        }
        content()
    }
}

@Composable
private fun GlassChip(
    label: String,
    active: Boolean,
    enabled: Boolean = true,
    accent: Color? = null,
    onClick: () -> Unit
) {
    val shape = RoundedCornerShape(50)
    val highlight = accent ?: OnGlass.BlueBright
    Row(
        Modifier
            .clip(shape)
            .background(
                if (active) {
                    Brush.verticalGradient(
                        if (accent != null) {
                            listOf(accent.copy(alpha = 0.95f), accent.copy(alpha = 0.72f))
                        } else {
                            listOf(Color(0xFF66BAFF), OnGlass.Blue)
                        }
                    )
                } else {
                    Brush.verticalGradient(
                        listOf(
                            Color.White.copy(alpha = 0.16f),
                            Color.White.copy(alpha = 0.05f)
                        )
                    )
                }
            )
            .border(
                1.dp,
                if (active) highlight.copy(alpha = 0.9f)
                else Color.White.copy(alpha = 0.22f),
                shape
            )
            .clickable(enabled = enabled) { onClick() }
            .padding(horizontal = 14.dp, vertical = 8.dp)
    ) {
        Text(
            label,
            style = MaterialTheme.typography.labelMedium,
            fontWeight = if (active) FontWeight.SemiBold else FontWeight.Medium,
            color = if (active) Color(0xFF02121F)
            else Color.White.copy(alpha = if (enabled) 0.86f else 0.35f)
        )
    }
}

@Composable
private fun PrimaryAction(
    text: String,
    modifier: Modifier = Modifier,
    onClick: () -> Unit
) {
    val shape = RoundedCornerShape(18.dp)
    Box(
        modifier
            .fillMaxWidth()
            .height(52.dp)
            .shadowGlassBlue(shape)
            .clip(shape)
            .background(
                Brush.verticalGradient(listOf(Color(0xFF79C8FF), Color(0xFF1D78DE)))
            )
            .clickable { onClick() },
        contentAlignment = Alignment.Center
    ) {
        Text(
            text,
            style = MaterialTheme.typography.titleSmall,
            fontWeight = FontWeight.SemiBold,
            color = Color(0xFF03121F)
        )
    }
}

private fun Modifier.shadowGlassBlue(shape: androidx.compose.ui.graphics.Shape): Modifier =
    this.shadow(
        elevation = 20.dp,
        shape = shape,
        clip = false,
        ambientColor = OnGlass.Blue.copy(alpha = 0.55f),
        spotColor = OnGlass.Blue.copy(alpha = 0.4f)
    )

@Composable
private fun FramingGrid() {
    val lineColor = Color.White.copy(alpha = 0.3f)
    Canvas(Modifier.fillMaxSize()) {
        val dx = size.width / 3f
        val dy = size.height / 3f
        for (i in 1..2) {
            drawLine(lineColor, Offset(dx * i, 0f), Offset(dx * i, size.height), strokeWidth = 2f)
            drawLine(lineColor, Offset(0f, dy * i), Offset(size.width, dy * i), strokeWidth = 2f)
        }
    }
}

@Composable
private fun StatusPill(
    running: Boolean,
    text: String,
    modifier: Modifier = Modifier,
    warning: Boolean = false,
    maxLines: Int = 1,
    onTap: (() -> Unit)? = null
) {
    Row(
        modifier
            .then(if (onTap != null) Modifier.clickable { onTap() } else Modifier)
            .glassSurface(
                shape = RoundedCornerShape(50),
                tint = Color.Black,
                fillAlpha = 0.46f,
                strokeAlpha = 0.32f,
                elevation = 8
            )
            .padding(horizontal = 12.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically
    ) {
        Box(
            Modifier
                .size(8.dp)
                .clip(CircleShape)
                .background(
                    when {
                        warning -> Color(0xFFFFB020)
                        running -> Color(0xFF4ADE80)
                        else -> OnGlass.Muted
                    }
                )
        )
        Spacer(Modifier.width(8.dp))
        Text(
            text,
            style = MaterialTheme.typography.labelMedium,
            color = OnGlass.Text,
            maxLines = maxLines,
            overflow = TextOverflow.Ellipsis
        )
    }
}

@Composable
private fun LabeledSlider(
    label: String,
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    valueText: String,
    onChange: (Float) -> Unit
) {
    Column {
        Row(
            Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text(label, style = MaterialTheme.typography.labelLarge, color = OnGlass.Text)
            Text(
                valueText,
                style = MaterialTheme.typography.labelLarge,
                color = OnGlass.BlueBright
            )
        }
        Slider(
            value = value.coerceIn(range.start, range.endInclusive),
            onValueChange = onChange,
            valueRange = range
        )
    }
}

// ---------------------------------------------------------------- pantalla --

@Composable
private fun ScreenTab(onMenu: () -> Unit) {
    val context = LocalContext.current
    // El servicio de captura es la fuente de verdad: si sigue emitiendo, la pestaña
    // lo muestra aunque la actividad se haya recreado o se haya cambiado de sección.
    val streaming = ScreenCaptureService.running.value
    var height by remember { mutableIntStateOf(1080) }
    var audioMode by remember { mutableIntStateOf(ScreenCaptureService.AUDIO_SYSTEM) }
    val systemAudioSupported = Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q
    val manager = remember {
        context.getSystemService(Context.MEDIA_PROJECTION_SERVICE) as MediaProjectionManager
    }
    val launcher = rememberLauncherForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        val data = result.data
        if (result.resultCode == Activity.RESULT_OK && data != null) {
            runCatching {
                ContextCompat.startForegroundService(
                    context,
                    ScreenCaptureService.startIntent(
                        context,
                        result.resultCode,
                        data,
                        height,
                        audioMode
                    )
                )
            }
        }
    }

    Column(Modifier.fillMaxSize()) {
        TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Pantalla",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )

        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 14.dp, vertical = 6.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            GlassPanel {
                Text(
                    "Pantalla como fuente ON",
                    style = MaterialTheme.typography.titleMedium,
                    color = OnGlass.Text
                )
                Text(
                    "Se transmite la pantalla completa del dispositivo, incluida cualquier " +
                        "aplicación abierta. Al iniciar, Android pide confirmación de captura.",
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
                Spacer(Modifier.height(4.dp))
                PrimaryAction(
                    text = if (streaming) "Detener captura" else "Iniciar captura de pantalla"
                ) {
                    if (streaming) {
                        context.startService(ScreenCaptureService.stopIntent(context))
                    } else {
                        launcher.launch(manager.createScreenCaptureIntent())
                    }
                }
                StatusPill(
                    running = streaming,
                    text = if (streaming) "Transmitiendo la pantalla" else "Detenido"
                )
                if (streaming && !Settings.canDrawOverlays(context)) {
                    Text(
                        "Concede «Mostrar sobre otras apps» para ver el punto rojo de emisión. " +
                            "Ese punto usa una capa segura, así que no aparece en la fuente ON.",
                        style = MaterialTheme.typography.bodySmall,
                        color = OnGlass.Muted
                    )
                    PrimaryAction("Permitir superposición") {
                        runCatching {
                            context.startActivity(
                                Intent(
                                    Settings.ACTION_MANAGE_OVERLAY_PERMISSION,
                                    android.net.Uri.parse("package:${context.packageName}")
                                )
                            )
                        }
                    }
                }
            }

            GlassPanel(title = "Resolución de salida") {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    GlassChip("1080p", height == 1080) { height = 1080 }
                    GlassChip("720p", height == 720) { height = 720 }
                }
            }

            GlassPanel(title = "Audio de la transmisión") {
                Row(
                    Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    GlassChip(
                        label = "Audio del sistema",
                        active = audioMode == ScreenCaptureService.AUDIO_SYSTEM,
                        enabled = systemAudioSupported && !streaming
                    ) { audioMode = ScreenCaptureService.AUDIO_SYSTEM }
                    GlassChip(
                        label = "Micrófono",
                        active = audioMode == ScreenCaptureService.AUDIO_MIC,
                        enabled = !streaming
                    ) { audioMode = ScreenCaptureService.AUDIO_MIC }
                    GlassChip(
                        label = "Sin audio",
                        active = audioMode == ScreenCaptureService.AUDIO_NONE,
                        enabled = !streaming
                    ) { audioMode = ScreenCaptureService.AUDIO_NONE }
                }
                Text(
                    if (systemAudioSupported) {
                        "El audio del sistema captura lo que reproducen otras apps (vídeo, " +
                            "música, navegador) mientras compartes la pantalla."
                    } else {
                        "El audio del sistema necesita Android 10 o superior; en este " +
                            "dispositivo puedes usar el micrófono."
                    },
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
                Text(
                    "La fuente aparece como «ON For Android Pantalla».",
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
            }
        }
    }
}

// ----------------------------------------------------------------- monitor --

@Composable
private fun MonitorTab(onMenu: () -> Unit) {
    val scope = rememberCoroutineScope()
    val receiver = remember { OnReceiverController() }
    var sources by remember { mutableStateOf(emptyList<OnSource>()) }
    var playing by remember { mutableStateOf<OnSource?>(null) }
    var frame by remember { mutableStateOf<Bitmap?>(null) }
    var audio by remember { mutableStateOf(true) }
    var frameSeq by remember { mutableIntStateOf(0) }
    var fullscreen by remember { mutableStateOf(false) }
    var clean by rememberSaveable { mutableStateOf(false) }
    var cleanHint by remember { mutableStateOf(false) }
    var stats by remember { mutableStateOf(StreamStats()) }
    var proxy by remember { mutableStateOf(false) }
    // Caudal medido con el flujo completo, para decir en pantalla cuánto baja el proxy.
    var nativeMbps by remember { mutableStateOf(0f) }
    var net by remember { mutableStateOf(LocalNetwork(false, "", "", false)) }
    var guides by remember { mutableIntStateOf(0) }
    val activity = LocalContext.current as? Activity
    val context = LocalContext.current
    val prefs = remember { context.getSharedPreferences("on_monitor", Context.MODE_PRIVATE) }
    // Resolución de recepción ON: 0 = la de la fuente, o el alto máximo pedido.
    // El hilo de recepción lee el valor atómico, sin depender de la instantánea de Compose.
    val rxHeightLimit = remember {
        java.util.concurrent.atomic.AtomicInteger(prefs.getInt("on_rx_height", 0))
    }
    var rxHeight by remember { mutableIntStateOf(rxHeightLimit.get()) }
    var manualIps by remember {
        mutableStateOf(prefs.getStringSet("ips", emptySet())?.sorted().orEmpty())
    }
    var newIp by remember { mutableStateOf("") }
    val openSource: (OnSource) -> Unit = { chosen ->
        playing = chosen
        // 720p/540p piden además el flujo proxy: sin eso sólo bajarían los píxeles
        // del teléfono y el caudal de red seguiría siendo el de la fuente.
        val reduced = proxy || rxHeightLimit.get() != 0
        receiver.start(
            scope = scope,
            source = chosen,
            audioEnabled = { audio },
            lowBandwidth = reduced,
            maxHeight = { rxHeightLimit.get() },
            onFrame = { bitmap ->
                frame = bitmap
                frameSeq++
            },
            onStats = { values ->
                stats = values
                if (!reduced && values.fps > 1f) nativeMbps = values.mbps
            }
        )
    }

    /** Reabre la fuente para que el cambio de resolución y de proxy valga ya. */
    val reconnectSource: () -> Unit = {
        playing?.let { current ->
            receiver.stop()
            openSource(current)
        }
    }

    // Pantalla completa y vista limpia ocultan cabecera, lista y barras del sistema.
    LaunchedEffect(fullscreen, clean) {
        setSystemBarsVisible(activity, !(fullscreen || clean))
    }
    // La vista limpia deja solo la imagen: un aviso breve recuerda cómo salir.
    LaunchedEffect(clean) {
        monitorClean.value = clean
        if (!clean) {
            cleanHint = false
            return@LaunchedEffect
        }
        cleanHint = true
        delay(2200)
        cleanHint = false
    }
    // Al dejar de recibir una fuente se sale de pantalla completa y de la vista limpia.
    LaunchedEffect(playing) {
        if (playing == null) {
            fullscreen = false
            clean = false
        }
    }
    DisposableEffect(Unit) {
        onDispose { setSystemBarsVisible(activity, true) }
    }

    LaunchedEffect(Unit) {
        // Las IPs extra se aplican al abrir la app y desde «Descubrimiento».
        OnDiscovery.start()
        while (true) {
            // Con datos móviles activos los sockets del proceso tienen que
            // quedar en una placa local o el anuncio de las fuentes no llega.
            withContext(Dispatchers.IO) { ensureLocalBinding(context) }
            // La búsqueda corre en su propio hilo: acá sólo se lee lo último
            // encontrado, sin esperas que vacíen la lista.
            sources = OnDiscovery.sources()
            MulticastLock.ensure(context)
            net = withContext(Dispatchers.IO) { localNetwork(context) }
            delay(800)
        }
    }
    DisposableEffect(Unit) {
        onDispose {
            monitorClean.value = false
            receiver.stop()
            // El finder es compartido y no se destruye: cerrarlo con una
            // búsqueda en vuelo hacía caer libndi en su propio hilo.
        }
    }

    Column(Modifier.fillMaxSize()) {
        if (!fullscreen && !clean && !pipActive.value) TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Monitor",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )

        BoxWithConstraints(Modifier.weight(1f).fillMaxWidth()) {
            val landscape = maxWidth > maxHeight
            val viewer: @Composable (Modifier) -> Unit = { modifier ->
                Box(
                    modifier
                        .background(Color.Black)
                        .then(
                            // En vista limpia toda la imagen es el botón de salida.
                            if (clean) {
                                Modifier.pointerInput(Unit) {
                                    detectTapGestures { clean = false }
                                }
                            } else {
                                Modifier
                            }
                        ),
                    contentAlignment = Alignment.Center
                ) {
                    val current = frame
                    val tick = frameSeq
                    if (current != null) {
                        AndroidView(
                            factory = { ctx -> OnVideoView(ctx) },
                            update = { view -> if (tick >= 0) view.setFrame(current) },
                            modifier = Modifier.fillMaxSize()
                        )
                    } else {
                        Text("Sin señal", color = Color(0xFF6B7785))
                    }
                    if (!clean && !pipActive.value) {
                        Row(
                            Modifier
                                .align(Alignment.TopStart)
                                .padding(12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            GlassChip("Menú", false) { onMenu() }
                            StatusPill(
                                running = playing != null,
                                text = playing?.name ?: "Monitor ON"
                            )
                        }
                        Row(
                            Modifier
                                .align(Alignment.TopEnd)
                                .padding(12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            if (playing != null) {
                                GlassChip("PiP", pipActive.value) { enterPip(activity) }
                                GlassChip("Vista limpia", false) { clean = true }
                                GlassChip(
                                    if (fullscreen) "Salir" else "Pantalla completa",
                                    fullscreen
                                ) { fullscreen = !fullscreen }
                            }
                        }
                        GuidesOverlay(guides)
                        if (playing != null) {
                            LevelMeter(
                                left = stats.levelLeft,
                                right = stats.levelRight,
                                modifier = Modifier
                                    .align(Alignment.BottomStart)
                                    .padding(14.dp)
                            )
                            Text(
                                (if (stats.width > 0) {
                                    "${stats.width}×${stats.height} · "
                                } else {
                                    ""
                                }) +
                                    "${String.format("%.1f", stats.fps)} fps · " +
                                    "${String.format("%.1f", stats.mbps)} Mb/s",
                                fontSize = 10.sp,
                                color = OnGlass.Muted,
                                modifier = Modifier
                                    .align(Alignment.BottomEnd)
                                    .padding(14.dp)
                            )
                        }
                    } else if (cleanHint) {
                        Text(
                            "Vista limpia · toca la imagen para salir",
                            fontSize = 11.sp,
                            color = Color.White,
                            modifier = Modifier
                                .align(Alignment.BottomCenter)
                                .padding(18.dp)
                                .clip(RoundedCornerShape(50))
                                .background(Color(0x66000000))
                                .padding(horizontal = 12.dp, vertical = 6.dp)
                        )
                    }
                }
            }
            val list: @Composable (Modifier) -> Unit = { modifier ->
                Column(
                    modifier
                        .verticalScroll(rememberScrollState())
                        .padding(horizontal = 14.dp, vertical = 12.dp),
                    verticalArrangement = Arrangement.spacedBy(14.dp)
                ) {
                    GlassPanel {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(
                                "Fuentes en la red",
                                style = MaterialTheme.typography.titleMedium,
                                color = OnGlass.Text,
                                modifier = Modifier.weight(1f)
                            )
                            GlassChip("Audio", audio) { audio = !audio }
                            GlassChip("Proxy", proxy || rxHeight != 0) {
                                if (proxy || rxHeight != 0) {
                                    // Apagar el proxy devuelve la fuente a su flujo completo.
                                    proxy = false
                                    rxHeight = 0
                                    rxHeightLimit.set(0)
                                    prefs.edit().putInt("on_rx_height", 0).apply()
                                } else {
                                    proxy = true
                                }
                                reconnectSource()
                            }
                            GlassChip(
                                when (guides) {
                                    0 -> "Guías"
                                    1 -> "Tercios"
                                    2 -> "2.39"
                                    3 -> "4:3"
                                    else -> "9:16"
                                },
                                guides > 0
                            ) { guides = (guides + 1) % 5 }
                        }

                        Row(
                            Modifier
                                .fillMaxWidth()
                                .padding(top = 8.dp)
                                .horizontalScroll(rememberScrollState()),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp)
                        ) {
                            Text(
                                "Recepción",
                                style = MaterialTheme.typography.labelSmall,
                                color = OnGlass.Muted
                            )
                            listOf(0 to "Nativa", 720 to "720p", 540 to "540p")
                                .forEach { option ->
                                    GlassChip(option.second, rxHeight == option.first) {
                                        rxHeight = option.first
                                        rxHeightLimit.set(option.first)
                                        // Bajar resolución también pide el flujo proxy al
                                        // emisor, así que el caudal de red baja de verdad.
                                        proxy = option.first != 0
                                        prefs.edit()
                                            .putInt("on_rx_height", option.first)
                                            .apply()
                                        reconnectSource()
                                    }
                                }
                        }
                        val reducedRx = proxy || rxHeight != 0
                        Text(
                            when (rxHeight) {
                                720 -> "720p: el visor mueve el 44 % de los píxeles de un " +
                                    "cuadro 1080p."
                                540 -> "540p: el visor mueve el 25 % de los píxeles de un " +
                                    "cuadro 1080p."
                                else -> "Nativa: el cuadro llega al tamaño de la fuente."
                            } + " " + when {
                                !reducedRx ->
                                    "Sin proxy llega el flujo completo de la fuente, con todo " +
                                        "su caudal de red."
                                nativeMbps > 0.2f && stats.mbps > 0.05f ->
                                    "Con proxy el emisor manda su flujo reducido: el caudal " +
                                        "real bajó de " + String.format("%.1f", nativeMbps) +
                                        " Mb/s a " + String.format("%.1f", stats.mbps) + " Mb/s (" +
                                        "−" + ((1f - stats.mbps / nativeMbps) * 100f)
                                            .coerceIn(0f, 100f).toInt() + " %)."
                                else ->
                                    "Con proxy el emisor manda su flujo reducido, normalmente " +
                                        "un tercio del caudal o menos; ahora llegan " +
                                        String.format("%.1f", stats.mbps) + " Mb/s. Si la " +
                                        "fuente no publica proxy, ON entrega el flujo completo."
                            },
                            style = MaterialTheme.typography.bodySmall,
                            color = OnGlass.Muted
                        )

                        if (sources.isEmpty()) {
                            Text(
                                if (!net.local) {
                                    "Estás en datos móviles: conectate a la misma red que la " +
                                        "PC (Wi-Fi o cable) para ver sus fuentes ON."
                                } else {
                                    "Buscando fuentes ON en " +
                                        net.address.ifBlank { "la red local" } +
                                        "… revisá que la PC esté en esa misma red y que el " +
                                        "multicast no esté bloqueado."
                                },
                                style = MaterialTheme.typography.bodySmall,
                                color = OnGlass.Muted
                            )
                        }
                        Text(
                            net.label + " · multicast " +
                                if (net.multicast) "activo" else "apagado",
                            style = MaterialTheme.typography.labelSmall,
                            color = OnGlass.Muted
                        )

                        sources.forEach { source ->
                            Row(
                                Modifier
                                    .fillMaxWidth()
                                    .glassSurface(
                                        shape = RoundedCornerShape(16.dp),
                                        fillAlpha = 0.08f,
                                        elevation = 4
                                    )
                                    .padding(horizontal = 12.dp, vertical = 8.dp),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Column(Modifier.weight(1f)) {
                                    Text(
                                        source.name,
                                        style = MaterialTheme.typography.bodyMedium,
                                        color = OnGlass.Text,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                    Text(
                                        source.url,
                                        style = MaterialTheme.typography.labelSmall,
                                        color = OnGlass.Muted,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                }
                                if (playing?.fullName == source.fullName) {
                                    TextButton(onClick = {
                                        receiver.stop()
                                        playing = null
                                        frame = null
                                    }) {
                                        Text("Parar", color = OnGlass.BlueBright)
                                    }
                                } else {
                                    TextButton(onClick = { openSource(source) }) {
                                        Text("Ver", color = OnGlass.BlueBright)
                                    }
                                }
                            }
                        }
                    }

                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Box(
                            Modifier
                                .weight(1f)
                                .clip(RoundedCornerShape(12.dp))
                                .background(Color(0x33FFFFFF))
                                .padding(horizontal = 10.dp, vertical = 8.dp)
                        ) {
                            if (newIp.isEmpty()) {
                                Text(
                                    "IP de la fuente, p. ej. 192.168.1.20:5961",
                                    fontSize = 11.sp,
                                    color = OnGlass.Muted
                                )
                            }
                            androidx.compose.foundation.text.BasicTextField(
                                value = newIp,
                                onValueChange = { newIp = it },
                                singleLine = true,
                                textStyle = androidx.compose.ui.text.TextStyle(
                                    color = OnGlass.Text,
                                    fontSize = 13.sp
                                ),
                                cursorBrush = androidx.compose.ui.graphics.SolidColor(
                                    OnGlass.BlueBright
                                )
                            )
                        }
                        Spacer(Modifier.width(8.dp))
                        GlassChip("Añadir IP", false, newIp.isNotBlank()) {
                            val address = newIp.trim().let {
                                if (it.contains(':')) it else "$it:5961"
                            }
                            val updated = (manualIps + address).distinct().sorted()
                            manualIps = updated
                            prefs.edit().putStringSet("ips", updated.toSet()).apply()
                            newIp = ""
                        }
                    }

                    Text(
                        "Las IPs extra o el servidor ON Discovery se configuran una sola vez para toda la app, en «Descubrimiento» (menú).",
                        style = MaterialTheme.typography.labelSmall,
                        color = OnGlass.Muted
                    )

                    manualIps.forEach { address ->
                        Row(
                            Modifier
                                .fillMaxWidth()
                                .glassSurface(
                                    shape = RoundedCornerShape(16.dp),
                                    fillAlpha = 0.08f,
                                    elevation = 4
                                )
                                .padding(horizontal = 12.dp, vertical = 8.dp),
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Column(Modifier.weight(1f)) {
                                Text(
                                    "IP $address",
                                    style = MaterialTheme.typography.bodyMedium,
                                    color = OnGlass.Text,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis
                                )
                                Text(
                                    "Fuente manual",
                                    style = MaterialTheme.typography.labelSmall,
                                    color = OnGlass.Muted
                                )
                            }
                            if (playing?.url == address) {
                                TextButton(onClick = {
                                    receiver.stop()
                                    playing = null
                                    frame = null
                                }) {
                                    Text("Parar", color = OnGlass.BlueBright)
                                }
                            } else {
                                TextButton(onClick = {
                                    openSource(OnSource("IP $address", "", address))
                                }) {
                                    Text("Ver", color = OnGlass.BlueBright)
                                }
                            }
                            TextButton(onClick = {
                                val updated = manualIps - address
                                manualIps = updated
                                prefs.edit().putStringSet("ips", updated.toSet()).apply()
                            }) {
                                Text("Quitar", color = OnGlass.Muted)
                            }
                        }
                    }

                    if (playing != null) {
                        val audioLine = when {
                            stats.audioRate == 0 && stats.audioPackets == 0 ->
                                "Audio: sin paquetes recibidos"
                            stats.audioProblem.isNotEmpty() -> "Audio: ${stats.audioProblem}"
                            else -> "Audio: ${stats.audioRate / 1000} kHz · " +
                                "${stats.audioChannels} canales · ${stats.audioPackets} pkt"
                        }
                        Text(
                            audioLine,
                            style = MaterialTheme.typography.labelSmall,
                            color = OnGlass.Muted
                        )
                    }
                }
            }

            if (fullscreen || clean || pipActive.value) {
                viewer(Modifier.fillMaxSize())
            } else if (landscape) {
                Row(Modifier.fillMaxSize()) {
                    viewer(Modifier.weight(1f).fillMaxHeight())
                    list(Modifier.width(380.dp).fillMaxHeight())
                }
            } else {
                Column(Modifier.fillMaxSize()) {
                    viewer(Modifier.fillMaxWidth().aspectRatio(16f / 9f))
                    list(Modifier.weight(1f).fillMaxWidth())
                }
            }
        }
    }
}

// -------------------------------------------------------------- multimedia --

/** Encaja la vista en el espacio disponible con [aspect], sin recortar ni deformar. */
private fun Modifier.fitViewport(aspect: Float): Modifier = layout { measurable, constraints ->
    val maxWidth = constraints.maxWidth
    val maxHeight = constraints.maxHeight
    if (aspect <= 0f || maxWidth <= 0 || maxHeight <= 0) {
        val placeable = measurable.measure(constraints)
        return@layout layout(placeable.width, placeable.height) { placeable.place(0, 0) }
    }
    var fitWidth = maxWidth.toFloat()
    var fitHeight = fitWidth / aspect
    if (fitHeight > maxHeight) {
        fitHeight = maxHeight.toFloat()
        fitWidth = fitHeight * aspect
    }
    val placeable = measurable.measure(
        Constraints.fixed(fitWidth.roundToInt(), fitHeight.roundToInt())
    )
    layout(maxWidth, maxHeight) {
        placeable.place(
            ((maxWidth - placeable.width) / 2f).roundToInt(),
            ((maxHeight - placeable.height) / 2f).roundToInt()
        )
    }
}

/**
 * Dibuja un cuadro de cámara en RGBA encajado en el espacio disponible.
 *
 * El búfer llega en orden RGBA, que es como Android guarda ARGB_8888 en memoria,
 * así que se pinta tal cual: sin invertir canales, con los mismos colores que
 * viajan por ON. El escalado es uniforme (min) para que la imagen no se deforme.
 */
private class CameraPreviewView(context: Context) : android.view.View(context) {

    private var bitmap: Bitmap? = null
    private val paint = Paint(Paint.FILTER_BITMAP_FLAG)
    private val target = Rect()

    fun setFrame(frame: Bitmap) {
        bitmap = frame
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        canvas.drawColor(AndroidColor.BLACK)
        val bmp = bitmap ?: return
        val scale = minOf(width.toFloat() / bmp.width, height.toFloat() / bmp.height)
        val drawW = (bmp.width * scale).toInt()
        val drawH = (bmp.height * scale).toInt()
        val left = (width - drawW) / 2
        val top = (height - drawH) / 2
        target.set(left, top, left + drawW, top + drawH)
        canvas.drawBitmap(bmp, null, target, paint)
    }
}

/** Vista simple que dibuja el frame ON escalado y centrado. */
private class OnVideoView(context: Context) : android.view.View(context) {

    private var bitmap: Bitmap? = null
    private val paint = Paint(Paint.FILTER_BITMAP_FLAG)
    private val target = Rect()

    fun setFrame(frame: Bitmap) {
        bitmap = frame
        invalidate()
    }

    override fun onDraw(canvas: Canvas) {
        canvas.drawColor(AndroidColor.BLACK)
        val bmp = bitmap ?: return
        val scale = minOf(width.toFloat() / bmp.width, height.toFloat() / bmp.height)
        val drawW = (bmp.width * scale).toInt()
        val drawH = (bmp.height * scale).toInt()
        val left = (width - drawW) / 2
        val top = (height - drawH) / 2
        target.set(left, top, left + drawW, top + drawH)
        canvas.drawBitmap(bmp, null, target, paint)
    }
}

// -------------------------------------------------------------- multimedia --

/** Tipo de archivo por MIME y, si el proveedor no lo informa, por la extensión. */
private fun mediaKindFor(context: Context, uri: android.net.Uri): MediaKind? {
    val mime = runCatching { context.contentResolver.getType(uri) }
        .getOrNull().orEmpty().lowercase()
    when {
        mime.startsWith("video/") -> return MediaKind.VIDEO
        mime.startsWith("image/") -> return MediaKind.IMAGE
        mime.startsWith("audio/") -> return MediaKind.AUDIO
    }
    return when (uri.lastPathSegment?.substringAfterLast('.', "")?.lowercase()) {
        "mp4", "m4v", "mkv", "mov", "webm", "avi", "3gp", "ts", "mts" -> MediaKind.VIDEO
        "jpg", "jpeg", "png", "gif", "webp", "bmp", "heic", "heif", "avif" -> MediaKind.IMAGE
        "mp3", "wav", "aac", "m4a", "flac", "ogg", "opus", "amr" -> MediaKind.AUDIO
        else -> null
    }
}

private fun queryDisplayName(context: Context, uri: android.net.Uri): String {
    runCatching {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
            ?.use { cursor ->
                if (cursor.moveToFirst()) return cursor.getString(0)
            }
    }
    return uri.lastPathSegment?.substringAfterLast('/') ?: "Archivo"
}


// ------------------------------------------------------------------- audio --

/** Fuente ON de solo audio: micrófono, archivo o audio del sistema. */
@Composable
private fun AudioTab(onMenu: () -> Unit) {
    val context = LocalContext.current
    val source = remember { AudioOnSource(context.applicationContext) }
    val projectionManager = remember {
        context.getSystemService(Context.MEDIA_PROJECTION_SERVICE) as? android.media.projection.MediaProjectionManager
    }
    var status by remember { mutableStateOf("Elige micrófono, archivo o audio del sistema") }
    var running by remember { mutableStateOf(false) }
    var mode by remember { mutableIntStateOf(0) }
    var fileName by remember { mutableStateOf<String?>(null) }
    var picked by remember { mutableStateOf<android.net.Uri?>(null) }
    val systemRunning = SystemAudioService.running.value
    val systemStatus = SystemAudioService.status.value
    val systemDetail = SystemAudioService.detail.value
    val canRecord = ContextCompat.checkSelfPermission(
        context,
        Manifest.permission.RECORD_AUDIO
    ) == PackageManager.PERMISSION_GRANTED

    val picker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenDocument()
    ) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        runCatching {
            context.contentResolver.takePersistableUriPermission(
                uri,
                Intent.FLAG_GRANT_READ_URI_PERMISSION
            )
        }
        picked = uri
        fileName = queryDisplayName(context, uri)
        mode = 1
    }

    val projectionLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.StartActivityForResult()
    ) { result ->
        val data = result.data
        if (result.resultCode == Activity.RESULT_OK && data != null) {
            ContextCompat.startForegroundService(
                context,
                SystemAudioService.startIntent(context, result.resultCode, data)
            )
            mode = 2
            status = "Capturando el audio del sistema…"
        } else {
            status = "Permiso de captura de audio denegado"
        }
    }

    var pendingMode by remember { mutableIntStateOf(-1) }
    val audioPermission = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        val target = pendingMode
        pendingMode = -1
        if (!granted) {
            status = "Sin permiso de micrófono no se puede capturar audio"
        } else if (target == 2) {
            val intent = projectionManager?.createScreenCaptureIntent()
            if (intent != null) {
                projectionLauncher.launch(intent)
            } else {
                status = "Este dispositivo no permite capturar audio del sistema"
            }
        } else if (target == 0) {
            running = source.startMicrophone("ON For Android Audio")
            if (!running) status = "No se pudo iniciar la fuente de audio"
        }
    }

    DisposableEffect(Unit) {
        source.onStatus = { status = it }
        onDispose { source.stop() }
    }

    Column(Modifier.fillMaxSize()) {
        TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Audio",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )

        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 14.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            GlassPanel {
                Text(
                    "Fuente de solo audio",
                    style = MaterialTheme.typography.titleMedium,
                    color = OnGlass.Text
                )
                Text(
                    "Publica el micrófono, un archivo o el sonido de otras apps como fuente " +
                        "ON. No se envía vídeo: la fuente lleva un cuadro negro para que los " +
                        "receptores la listen.",
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
                Row(
                    Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    GlassChip("Micrófono", mode == 0, enabled = !running && !systemRunning) {
                        mode = 0
                    }
                    GlassChip(
                        "Archivo",
                        mode == 1,
                        enabled = !running && !systemRunning && fileName != null
                    ) { mode = 1 }
                    GlassChip("Sistema", mode == 2, enabled = !running) { mode = 2 }
                }
                if (mode == 1) {
                    fileName?.let { name ->
                        Text(
                            name,
                            style = MaterialTheme.typography.bodySmall,
                            color = OnGlass.Text,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
                if (mode == 2) {
                    Text(
                        "Se envía el audio que reproducen otras apps (Android 10 o superior). " +
                            "Al iniciar, el sistema pide permiso de captura; no se comparte la " +
                            "pantalla. Hace falta también el permiso de micrófono, y las apps " +
                            "pueden bloquear su propio audio.",
                        style = MaterialTheme.typography.bodySmall,
                        color = OnGlass.Muted
                    )
                }
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    PrimaryAction(
                        if (mode == 2) {
                            if (systemRunning) "Detener" else "Iniciar"
                        } else if (running) {
                            "Detener"
                        } else {
                            "Iniciar"
                        }
                    ) {
                        when (mode) {
                            2 -> {
                                if (systemRunning) {
                                    context.startService(SystemAudioService.stopIntent(context))
                                } else if (!canRecord) {
                                    pendingMode = 2
                                    status = "Concede el micrófono para capturar audio"
                                    audioPermission.launch(Manifest.permission.RECORD_AUDIO)
                                } else {
                                    val intent = projectionManager?.createScreenCaptureIntent()
                                    if (intent != null) {
                                        projectionLauncher.launch(intent)
                                    } else {
                                        status = "Este dispositivo no permite capturar audio"
                                    }
                                }
                            }

                            else -> {
                                if (running) {
                                    source.stop()
                                    running = false
                                    status = "Detenido"
                                } else if (mode == 0 && !canRecord) {
                                    pendingMode = 0
                                    status = "Concede el micrófono para enviar audio"
                                    audioPermission.launch(Manifest.permission.RECORD_AUDIO)
                                } else {
                                    val name = "ON For Android Audio"
                                    running = if (mode == 0) {
                                        source.startMicrophone(name)
                                    } else {
                                        picked?.let { source.startFile(it, name) } ?: false
                                    }
                                    if (!running) {
                                        status = "No se pudo iniciar la fuente de audio"
                                    }
                                }
                            }
                        }
                    }
                    if (mode != 2) {
                        PrimaryAction("Elegir audio") { picker.launch(arrayOf("audio/*")) }
                    }
                }
                StatusPill(
                    running = running || systemRunning,
                    text = if (mode == 2 && systemStatus.isNotEmpty()) systemStatus else status
                )
                if (mode == 2) {
                    Text(
                        "Estado de la captura de audio del sistema",
                        style = MaterialTheme.typography.labelLarge,
                        color = OnGlass.Text
                    )
                    Text(
                        when {
                            systemRunning && systemStatus.isNotEmpty() -> systemStatus
                            systemRunning -> "Captura activa, sin datos todavía"
                            systemStatus.isNotEmpty() -> systemStatus
                            else -> "Sin captura en marcha"
                        },
                        style = MaterialTheme.typography.bodySmall,
                        color = OnGlass.Text
                    )
                    if (systemRunning && systemDetail.isNotEmpty()) {
                        Text(
                            systemDetail,
                            style = MaterialTheme.typography.bodySmall,
                            color = OnGlass.Muted
                        )
                    }
                    Text(
                        if (canRecord) {
                            "Permiso de micrófono (RECORD_AUDIO): concedido"
                        } else {
                            "Permiso de micrófono (RECORD_AUDIO): falta; pulsa Iniciar para concederlo"
                        },
                        style = MaterialTheme.typography.bodySmall,
                        color = OnGlass.Muted
                    )
                    Text(
                        "Motivos posibles si no llega sonido: permiso denegado, proyección detenida " +
                            "por el sistema (bloqueo de pantalla u otra captura) o una app que excluye " +
                            "su audio de la captura. Si llega silencio, prueba con YouTube o un " +
                            "reproductor del sistema.",
                        style = MaterialTheme.typography.bodySmall,
                        color = OnGlass.Muted
                    )
                }
            }
        }
    }
}

// -------------------------------------------------------------- multimedia --

/** Serializa un elemento de la lista como «uri␁nombre␁tipo». */
private fun MediaItem.encodeEntry(): String =
    "${uri}\u0001${name.replace('\n', ' ')}\u0001${kind.name}"

/** Reconstruye un elemento desde su forma guardada. */
private fun decodeMediaEntry(entry: String): MediaItem? {
    val parts = entry.split('\u0001')
    if (parts.size < 3) return null
    val kind = MediaKind.values().firstOrNull { it.name == parts[2] } ?: return null
    return MediaItem(android.net.Uri.parse(parts[0]), parts[1], kind)
}

/** Guarda en preferencias la lista de Multimedia: no se pierde al cerrar la app. */
private object MediaPlaylistStore {
    private const val PREFS = "multimedia"
    private const val KEY = "lista"

    fun load(context: Context): List<MediaItem> {
        val raw = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .getString(KEY, null) ?: return emptyList()
        return raw.lineSequence().mapNotNull { decodeMediaEntry(it) }.toList()
    }

    fun save(context: Context, items: List<MediaItem>) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
            .putString(KEY, items.joinToString("\n") { it.encodeEntry() })
            .apply()
    }
}

/** La lista sobrevive a la rotación y al cambio de pestaña. */
private val mediaPlaylistSaver = listSaver<List<MediaItem>, String>(
    save = { items -> items.map { it.encodeEntry() } },
    restore = { saved -> saved.mapNotNull { decodeMediaEntry(it) } }
)

/** Lista de reproducción de vídeo, fotos y audio publicada como fuente ON. */
@Composable
private fun MediaTab(
    playlist: List<MediaItem>,
    onPlaylistChange: (List<MediaItem>) -> Unit,
    onMenu: () -> Unit
) {
    val context = LocalContext.current
    val player = remember { MediaPlaylistPlayer(context.applicationContext) }
    var current by remember { mutableIntStateOf(-1) }
    var status by remember { mutableStateOf("Añade archivos para empezar") }
    var playing by remember { mutableStateOf(false) }
    var position by remember { mutableIntStateOf(0) }
    var duration by remember { mutableIntStateOf(0) }
    var loop by remember { mutableStateOf(true) }
    var sending by remember { mutableStateOf(false) }
    var preview by remember { mutableStateOf<Bitmap?>(null) }
    var previewTick by remember { mutableIntStateOf(0) }
    var rotation by remember { mutableIntStateOf(0) }

    fun bindPlayer() {
        player.onStatus = { status = it }
        player.onItem = { index, item ->
            current = index
            status = "Reproduciendo «${item.name}»"
        }
        player.onProgress = { pos, total, isPlaying ->
            position = pos
            duration = total
            playing = isPlaying
        }
        player.onEnded = {
            playing = false
            status = "Fin de la lista"
        }
        player.onPreview = { bitmap ->
            preview = bitmap
            previewTick++
        }
        player.setLooping(loop)
    }

    /** Arranca la fuente ON si estaba detenida, o alterna pausa y reproducción. */
    fun startOrToggle() {
        if (!sending) {
            // Tras detener, la fuente se vuelve a crear desde el elemento actual.
            bindPlayer()
            sending = player.start(
                playlist,
                "ON For Android Multimedia",
                if (current >= 0) current else 0
            )
            player.setExtraRotation(rotation)
            if (!sending) status = "No se pudo iniciar la fuente ON"
        } else {
            player.toggle()
        }
    }

    fun stopAll() {
        player.close()
        sending = false
        playing = false
        position = 0
        duration = 0
        preview = null
        status = "Detenido · pulsa Reproducir para reanudar"
    }

    /** Añade archivos a la lista (selector o «Abrir con ON App») y los emite. */
    fun addUris(uris: List<android.net.Uri>) {
        if (uris.isEmpty()) return
        val added = uris.mapNotNull { uri ->
            runCatching {
                context.contentResolver.takePersistableUriPermission(
                    uri,
                    Intent.FLAG_GRANT_READ_URI_PERMISSION
                )
            }
            val kind = mediaKindFor(context, uri) ?: return@mapNotNull null
            MediaItem(uri, queryDisplayName(context, uri), kind)
        }
        if (added.isEmpty()) {
            status = "No se reconocieron esos archivos"
            return
        }
        onPlaylistChange(playlist + added)
        bindPlayer()
        val from = if (current >= 0) current else 0
        sending = player.start(playlist, "ON For Android Multimedia", from)
        player.setExtraRotation(rotation)
        status = if (sending) {
            "Reproduciendo «${added.first().name}»"
        } else {
            "No se pudo iniciar la fuente ON"
        }
    }

    val picker = rememberLauncherForActivityResult(
        ActivityResultContracts.OpenMultipleDocuments()
    ) { uris -> addUris(uris) }

    // Un vídeo, una foto o un audio abierto desde otra app llega como ACTION_VIEW.
    LaunchedEffect(incomingMedia.size) {
        if (incomingMedia.isNotEmpty()) {
            val uris = incomingMedia.toList()
            incomingMedia.clear()
            addUris(uris)
        }
    }

    DisposableEffect(Unit) {
        onDispose { player.close() }
    }

    Column(Modifier.fillMaxSize()) {
        TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Multimedia",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )

        BoxWithConstraints(Modifier.weight(1f).fillMaxWidth()) {
            // En landscape la imagen y la barra de reproducción quedan siempre a la
            // vista, con la lista de archivos al costado, igual que en el monitor.
            val landscape = maxWidth > maxHeight

            /** Vista previa y barra de reproducción. */
            val stage: @Composable (Modifier, Boolean) -> Unit = { modifier, fill ->
                Column(modifier, verticalArrangement = Arrangement.spacedBy(10.dp)) {
                    Box(
                        modifier = (if (fill) {
                            Modifier.weight(1f)
                        } else {
                            Modifier.aspectRatio(16f / 9f)
                        })
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(18.dp))
                            .background(Color.Black),
                        contentAlignment = Alignment.Center
                    ) {
                        val shot = preview
                        val tick = previewTick
                        if (shot != null) {
                            AndroidView(
                                factory = { ctx -> OnVideoView(ctx) },
                                update = { view -> if (tick >= 0) view.setFrame(shot) },
                                modifier = Modifier.fillMaxSize()
                            )
                        } else {
                            Text(
                                "Sin vista previa",
                                style = MaterialTheme.typography.bodySmall,
                                color = OnGlass.Muted
                            )
                        }
                    }
                    StatusPill(running = sending, text = status)
                    if (duration > 0) {
                        Slider(
                            value = position.coerceIn(0, duration).toFloat(),
                            onValueChange = { position = it.roundToInt() },
                            onValueChangeFinished = { player.seekTo(position) },
                            valueRange = 0f..duration.toFloat().coerceAtLeast(1f)
                        )
                        Row(
                            Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Text(clockText(position / 1000), fontSize = 10.sp, color = OnGlass.Muted)
                            Text(clockText(duration / 1000), fontSize = 10.sp, color = OnGlass.Muted)
                        }
                    }
                    Row(
                        Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(
                            10.dp,
                            Alignment.CenterHorizontally
                        ),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        TransportButton(TransportGlyph.PREV, "Anterior", enabled = sending) {
                            player.previous()
                        }
                        TransportButton(TransportGlyph.STOP, "Detener", enabled = sending) {
                            stopAll()
                        }
                        TransportButton(
                            glyph = if (playing) TransportGlyph.PAUSE else TransportGlyph.PLAY,
                            description = if (playing) "Pausa" else "Reproducir",
                            enabled = playlist.isNotEmpty(),
                            primary = true
                        ) { startOrToggle() }
                        TransportButton(TransportGlyph.NEXT, "Siguiente", enabled = sending) {
                            player.next()
                        }
                        TransportButton(
                            glyph = TransportGlyph.LOOP,
                            description = "Bucle",
                            active = loop
                        ) {
                            loop = !loop
                            player.setLooping(loop)
                        }
                    }
                    Row(
                        Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        GlassChip("Girar $rotation°", rotation != 0) {
                            rotation = (rotation + 90) % 360
                            player.setExtraRotation(rotation)
                        }
                        Text(
                            "Anterior · detener · reproducir/pausa · siguiente · bucle. " +
                                "La barra de posición salta a cualquier punto.",
                            style = MaterialTheme.typography.labelSmall,
                            color = OnGlass.Muted,
                            modifier = Modifier.weight(1f)
                        )
                    }
                }
            }

            val listPanel: @Composable () -> Unit = {
                GlassPanel {
                    Text(
                        "Lista de reproducción",
                        style = MaterialTheme.typography.titleMedium,
                        color = OnGlass.Text
                    )
                    Text(
                        "Añade vídeos, fotos y audios: se emiten en orden por la misma fuente ON. " +
                            "El vídeo y el audio viajan sincronizados; las fotos duran 8 s.",
                        style = MaterialTheme.typography.bodySmall,
                        color = OnGlass.Muted
                    )
                    Row(
                        Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        PrimaryAction("Añadir archivos", Modifier.weight(1f)) {
                            picker.launch(arrayOf("video/*", "image/*", "audio/*"))
                        }
                        if (playlist.isNotEmpty()) {
                            PrimaryAction("Limpiar", Modifier.weight(1f)) {
                                player.close()
                                onPlaylistChange(emptyList())
                                current = -1
                                sending = false
                                playing = false
                                position = 0
                                duration = 0
                                preview = null
                                status = "Lista vacía"
                            }
                        }
                    }
                    Column(
                        Modifier
                            .fillMaxWidth()
                            .heightIn(max = if (landscape) 2000.dp else 240.dp)
                            .verticalScroll(rememberScrollState()),
                        verticalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        playlist.forEachIndexed { index, item ->
                            Row(
                                Modifier
                                    .fillMaxWidth()
                                    .glassSurface(
                                        shape = RoundedCornerShape(14.dp),
                                        fillAlpha = if (index == current) 0.18f else 0.06f,
                                        elevation = 2
                                    )
                                    .clickable {
                                        if (sending) {
                                            player.select(index)
                                        } else {
                                            bindPlayer()
                                            sending = player.start(
                                                playlist,
                                                "ON For Android Multimedia",
                                                index
                                            )
                                            player.setExtraRotation(rotation)
                                        }
                                        current = index
                                    }
                                    .padding(horizontal = 10.dp, vertical = 6.dp),
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Text(
                                    "${index + 1}.",
                                    fontSize = 11.sp,
                                    color = OnGlass.Muted,
                                    modifier = Modifier.width(26.dp)
                                )
                                Column(Modifier.weight(1f)) {
                                    Text(
                                        item.name,
                                        style = MaterialTheme.typography.bodySmall,
                                        color = OnGlass.Text,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                    Text(
                                        when (item.kind) {
                                            MediaKind.VIDEO -> "Vídeo"
                                            MediaKind.IMAGE -> "Foto"
                                            MediaKind.AUDIO -> "Audio"
                                        },
                                        fontSize = 10.sp,
                                        color = OnGlass.Muted
                                    )
                                }
                            }
                        }
                        if (playlist.isEmpty()) {
                            Text(
                                "La lista está vacía.",
                                style = MaterialTheme.typography.bodySmall,
                                color = OnGlass.Muted
                            )
                        }
                    }
                }
            }

            if (landscape) {
                Row(Modifier.fillMaxSize()) {
                    GlassPanel(
                        title = "Emisión",
                        modifier = Modifier
                            .weight(1f)
                            .fillMaxHeight()
                            .padding(start = 14.dp, top = 12.dp, bottom = 12.dp, end = 6.dp)
                    ) {
                        stage(Modifier.fillMaxSize(), true)
                    }
                    Column(
                        Modifier
                            .width(380.dp)
                            .fillMaxHeight()
                            .verticalScroll(rememberScrollState())
                            .padding(start = 6.dp, end = 14.dp, top = 12.dp, bottom = 12.dp),
                        verticalArrangement = Arrangement.spacedBy(14.dp)
                    ) {
                        listPanel()
                    }
                }
            } else {
                Column(
                    Modifier
                        .fillMaxSize()
                        .verticalScroll(rememberScrollState())
                        .padding(horizontal = 14.dp, vertical = 12.dp),
                    verticalArrangement = Arrangement.spacedBy(14.dp)
                ) {
                    GlassPanel(title = "Emisión") {
                        stage(Modifier.fillMaxWidth(), false)
                    }
                    listPanel()
                }
            }
        }
    }
}

// -------------------------------------------------------- descubrimiento ---

/**
 * Descubrimiento global: las IPs extra o el servidor ON Discovery son los
 * mismos para toda la app, así que se configuran una sola vez acá y valen para
 * Monitor, Router y cualquier otra herramienta que busque fuentes ON.
 */
@Composable
private fun DiscoveryTab(onMenu: () -> Unit) {
    val context = LocalContext.current
    val prefs = remember { context.getSharedPreferences("on_monitor", Context.MODE_PRIVATE) }
    var extraIps by remember { mutableStateOf(prefs.getString("extra_ips", "").orEmpty()) }
    var extraIpsDraft by remember { mutableStateOf(extraIps) }
    var net by remember { mutableStateOf(LocalNetwork(false, "", "", false)) }

    LaunchedEffect(Unit) {
        // Esta pestaña puede ser la primera que se abre: el buscador arranca acá.
        OnDiscovery.start()
        while (true) {
            withContext(Dispatchers.IO) { ensureLocalBinding(context) }
            MulticastLock.ensure(context)
            net = withContext(Dispatchers.IO) { localNetwork(context) }
            delay(1200)
        }
    }

    Column(Modifier.fillMaxSize()) {
        TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Descubrimiento",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )

        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 14.dp, vertical = 6.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            GlassPanel {
                Text(
                    "Descubrimiento ON",
                    style = MaterialTheme.typography.titleMedium,
                    color = OnGlass.Text
                )
                Text(
                    "Además de mDNS, ON consulta por unicast esas IPs: sirve para " +
                        "equipos de otra subred, de otra placa de red o un servidor " +
                        "Discovery. La misma configuración se usa en Monitor, Router y " +
                        "el resto de las herramientas ON.",
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(
                        Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(12.dp))
                            .background(Color(0x33FFFFFF))
                            .padding(horizontal = 10.dp, vertical = 8.dp)
                    ) {
                        if (extraIpsDraft.isEmpty()) {
                            Text(
                                "IPs extra o Discovery: 192.168.0.20, 10.0.0.5",
                                fontSize = 11.sp,
                                color = OnGlass.Muted
                            )
                        }
                        androidx.compose.foundation.text.BasicTextField(
                            value = extraIpsDraft,
                            onValueChange = { extraIpsDraft = it },
                            singleLine = true,
                            textStyle = androidx.compose.ui.text.TextStyle(
                                color = OnGlass.Text,
                                fontSize = 13.sp
                            ),
                            cursorBrush = androidx.compose.ui.graphics.SolidColor(
                                OnGlass.BlueBright
                            )
                        )
                    }
                    Spacer(Modifier.width(8.dp))
                    GlassChip("Aplicar", false, extraIpsDraft != extraIps) {
                        extraIps = extraIpsDraft
                        prefs.edit().putString("extra_ips", extraIps).apply()
                        OnDiscovery.configure(extraIps)
                    }
                }
                Text(
                    "Separá las direcciones con comas. Dejá el campo vacío para usar " +
                        "solo el descubrimiento mDNS de la red local.",
                    style = MaterialTheme.typography.labelSmall,
                    color = OnGlass.Muted
                )
            }

            GlassPanel(title = "Red local y multicast") {
                Text(
                    net.label + " · multicast " +
                        if (net.multicast) "activo" else "apagado",
                    style = MaterialTheme.typography.bodyMedium,
                    color = OnGlass.Text
                )
                Text(
                    "ON sale por la placa local del teléfono —Wi-Fi, Ethernet por USB-C " +
                        "o tethering USB— y no por los datos móviles. Si las fuentes no " +
                        "aparecen, revisá que estén en la misma red y que el router no " +
                        "aísle a los clientes.",
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
            }
        }
    }
}

// ---------------------------------------------------- ajustes de la emisión --

/** Configuración de la transmisión: nombre de la fuente, calidad, encuadre y audio. */
@Composable
private fun OnSettingsTab(
    camera: CameraUi,
    lifecycleOwner: LifecycleOwner,
    onMenu: () -> Unit
) {
    var draft by remember(camera.onName) { mutableStateOf(camera.onName) }
    val fpsNow = camera.measuredFps.roundToInt()
    val receptors = if (camera.connections == 1) "receptor" else "receptores"
    val statusLine = when {
        camera.running && fpsNow > 0 ->
            "Al aire · $fpsNow fps · ${camera.connections} $receptors"
        camera.running -> "Al aire · ${camera.connections} $receptors"
        camera.previewing -> "Vista previa encendida, sin emitir"
        else -> "Fuente detenida"
    }

    Column(Modifier.fillMaxSize()) {
        TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Ajustes ON",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )

        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 14.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            GlassPanel(title = "Fuente ON") {
                Text(
                    camera.onName,
                    style = MaterialTheme.typography.titleMedium,
                    color = OnGlass.Text
                )
                Text(
                    statusLine,
                    style = MaterialTheme.typography.bodySmall,
                    color = if (camera.running) OnGlass.BlueBright else OnGlass.Muted
                )
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(
                        Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(12.dp))
                            .background(Color(0x33FFFFFF))
                            .padding(horizontal = 10.dp, vertical = 8.dp)
                    ) {
                        if (draft.isEmpty()) {
                            Text(
                                "Nombre de la fuente",
                                fontSize = 11.sp,
                                color = OnGlass.Muted
                            )
                        }
                        androidx.compose.foundation.text.BasicTextField(
                            value = draft,
                            onValueChange = { draft = it },
                            singleLine = true,
                            textStyle = androidx.compose.ui.text.TextStyle(
                                color = OnGlass.Text,
                                fontSize = 13.sp
                            ),
                            cursorBrush = androidx.compose.ui.graphics.SolidColor(
                                OnGlass.BlueBright
                            )
                        )
                    }
                    Spacer(Modifier.width(8.dp))
                    GlassChip(
                        label = "Aplicar",
                        active = false,
                        enabled = cleanOnName(draft) != camera.onName
                    ) {
                        camera.setOnName(draft, lifecycleOwner)
                        draft = camera.onName
                    }
                }
                Text(
                    "Es el nombre con el que vMix, OBS, TriCaster y el resto de receptores " +
                        "ON ven esta cámara. Si la fuente está al aire, la emisión se " +
                        "reinicia unos segundos al aplicarlo.",
                    style = MaterialTheme.typography.labelSmall,
                    color = OnGlass.Muted
                )
            }

            GlassPanel(title = "Calidad de vídeo") {
                Text(
                    "${camera.height}p · ${camera.fps} fps",
                    style = MaterialTheme.typography.titleMedium,
                    color = OnGlass.Text
                )
                Row(
                    Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    cameraQualityPresets.forEach { preset ->
                        GlassChip(
                            label = "${preset.first}p${preset.second}",
                            active = camera.height == preset.first && camera.fps == preset.second
                        ) { camera.setQuality(preset.first, preset.second, lifecycleOwner) }
                    }
                }
                Text(
                    "Resolución y fps van juntos: la fuente ON se anuncia como una sola " +
                        "salida. 2160p30 pide un sensor de 8 MP o más; si el teléfono no la " +
                        "admite, elige 1080p.",
                    style = MaterialTheme.typography.labelSmall,
                    color = OnGlass.Muted
                )
            }

            GlassPanel(title = "Encuadre") {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    GlassChip(label = "16:9", active = !camera.fullSensor) {
                        camera.setFrame(false, lifecycleOwner)
                    }
                    GlassChip(label = "4:3 sensor completo", active = camera.fullSensor) {
                        camera.setFrame(true, lifecycleOwner)
                    }
                }
                Text(
                    "16:9 recorta el sensor al formato de vídeo; 4:3 usa el sensor completo " +
                        "y muestra más plano arriba y abajo.",
                    style = MaterialTheme.typography.labelSmall,
                    color = OnGlass.Muted
                )
            }

            GlassPanel(title = "Audio") {
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    GlassChip(
                        label = "Micrófono",
                        active = camera.audioSource == AudioSource.MICROPHONE && !camera.muted
                    ) { camera.setAudioSource(AudioSource.MICROPHONE, lifecycleOwner) }
                    GlassChip(
                        label = "Sistema",
                        active = camera.audioSource == AudioSource.SYSTEM
                    ) { camera.setAudioSource(AudioSource.SYSTEM, lifecycleOwner) }
                    GlassChip(
                        label = "Mic + Sistema",
                        active = camera.audioSource == AudioSource.MIXED
                    ) { camera.setAudioSource(AudioSource.MIXED, lifecycleOwner) }
                }
                Text(
                    "Ganancia del micrófono",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    audioGainSteps.forEach { step ->
                        GlassChip(
                            label = if (step.roundToInt() == 1) "1×" else "${step.roundToInt()}×",
                            active = abs(camera.audioGain - step) < 0.01f,
                            enabled = camera.withAudio
                        ) {
                            camera.audioGain = step
                            camera.session.setAudioGain(step)
                            camera.saveTransmissionSettings()
                        }
                    }
                }
                Text(
                    "La ganancia se aplica antes de ON: sube el nivel del micrófono sin " +
                        "tocar el del sistema, así que el receptor recibe la señal ya amplificada.",
                    style = MaterialTheme.typography.labelSmall,
                    color = OnGlass.Muted
                )
            }
        }
    }
}

// ------------------------------------------------------------------- router --

/** Estado visible de una salida del router. */
private data class RouteInfo(
    val running: Boolean = false,
    val source: String = "",
    val fps: Float = 0f,
    val mbps: Float = 0f,
    val size: String = "",
    val connections: Int = 0
)

private fun defaultRouteName(index: Int): String = "ON For Android Router ${index + 1}"

/** Salidas guardadas: "nombre<TAB>nombre completo<TAB>url" por línea. */
private fun readRouterRoutes(
    prefs: android.content.SharedPreferences
): List<Triple<String, String, String>> {
    val lines = prefs.getString("routes", "").orEmpty()
        .split('\n')
        .filter { it.isNotBlank() }
    if (lines.isEmpty()) return List(3) { Triple(defaultRouteName(it), "", "") }
    return lines.mapIndexed { index, line ->
        val parts = line.split('\t')
        Triple(
            parts.firstOrNull().orEmpty().ifBlank { defaultRouteName(index) },
            parts.getOrElse(1) { "" },
            parts.getOrElse(2) { "" }
        )
    }
}

private fun saveRouterRoutes(
    prefs: android.content.SharedPreferences,
    names: List<String>,
    chosen: List<OnSource?>
) {
    val text = names.indices.joinToString("\n") { index ->
        val source = chosen[index]
        "${names[index]}\t${source?.fullName.orEmpty()}\t${source?.url.orEmpty()}"
    }
    prefs.edit().putString("routes", text).apply()
}

/** Alto al que se pide la vista previa del router: calidad reducida a propósito. */
private const val ROUTER_PREVIEW_HEIGHT = 360

/**
 * Router ON: toma fuentes de la red y las vuelve a anunciar con nombre propio.
 *
 * Es el router del escritorio llevado al teléfono: cada salida tiene un nombre
 * ON visible para toda la red y reemite la fuente que se le asigne. La fuente
 * se puede cambiar en caliente sin tocar el nombre, así que un receptor (vMix,
 * OBS) que ya apunta a esa salida sigue conectado cuando cambia la entrada.
 */
@Composable
private fun RouterTab(onMenu: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val prefs = remember { context.getSharedPreferences("on_router", Context.MODE_PRIVATE) }
    val saved = remember { readRouterRoutes(prefs) }
    val routes = remember { List(saved.size) { OnRoute(scope) } }
    val names = remember { mutableStateListOf(*saved.map { it.first }.toTypedArray()) }
    val chosen = remember {
        mutableStateListOf<OnSource?>(
            *saved.map { entry ->
                if (entry.third.isBlank()) null
                else OnSource(entry.second.ifBlank { entry.third }, entry.second, entry.third)
            }.toTypedArray()
        )
    }
    val infos = remember {
        mutableStateListOf(*List(saved.size) { RouteInfo() }.toTypedArray())
    }
    var sources by remember { mutableStateOf(emptyList<OnSource>()) }
    var net by remember { mutableStateOf(LocalNetwork(false, "", "", false)) }
    var active by remember { mutableIntStateOf(0) }
    var notice by remember { mutableStateOf<String?>(null) }
    // Ventana de vista previa del router: muestra la fuente asignada a la
    // salida elegida, como el preview de ON Router.
    val previewer = remember { OnReceiverController() }
    var previewFrame by remember { mutableStateOf<Bitmap?>(null) }
    var previewSeq by remember { mutableIntStateOf(0) }
    var previewStats by remember { mutableStateOf(StreamStats()) }
    val previewSource = chosen.getOrNull(active)

    val startRoute: (Int, OnSource, String) -> Unit = { index, source, rawName ->
        val name = rawName.trim().ifBlank { defaultRouteName(index) }
        names[index] = name
        chosen[index] = source
        val route = routes[index]
        route.onStats = { fps, mbps, width, height ->
            infos[index] = infos[index].copy(
                fps = fps,
                mbps = mbps,
                size = if (width > 0) "${width}×${height}" else "",
                connections = route.connections()
            )
        }
        val running = route.start(name, source)
        infos[index] = RouteInfo(
            running = running,
            source = source.name,
            size = infos[index].size
        )
        if (!running) notice = "ON no pudo crear la salida «$name»"
        saveRouterRoutes(prefs, names, chosen)
    }

    val stopRoute: (Int) -> Unit = { index ->
        routes[index].onStats = null
        routes[index].stop()
        infos[index] = RouteInfo(source = infos[index].source)
    }

    val assign: (OnSource) -> Unit = { source ->
        val index = active
        chosen[index] = source
        if (infos[index].running) {
            startRoute(index, source, names[index])
        } else {
            infos[index] = infos[index].copy(source = source.name)
            saveRouterRoutes(prefs, names, chosen)
        }
    }

    DisposableEffect(Unit) {
        onDispose { routes.forEach { it.stop() } }
    }
    // La ventana sigue a la salida elegida: si cambia su fuente, se reabre.
    LaunchedEffect(active, previewSource?.fullName, previewSource?.url) {
        previewer.stop()
        previewFrame = null
        previewStats = StreamStats()
        val source = previewSource ?: return@LaunchedEffect
        previewer.start(
            scope = scope,
            source = source,
            audioEnabled = { false },
            // Calidad reducida: el flujo proxy de ON (no solo el reescalado local)
            // y un alto de 360 p, como la vista previa de ON Router.
            lowBandwidth = true,
            maxHeight = { ROUTER_PREVIEW_HEIGHT },
            onFrame = { bitmap ->
                previewFrame = bitmap
                previewSeq++
            },
            onStats = { previewStats = it }
        )
    }
    DisposableEffect(Unit) {
        onDispose { previewer.stop() }
    }

    LaunchedEffect(Unit) {
        // Las IPs extra se aplican al abrir la app y desde «Descubrimiento».
        OnDiscovery.start()
        // Las salidas que ya tenían fuente vuelven al aire solas al abrir la app.
        names.indices.forEach { index ->
            val source = chosen[index]
            if (source != null && !infos[index].running) startRoute(index, source, names[index])
        }
        while (true) {
            withContext(Dispatchers.IO) { ensureLocalBinding(context) }
            sources = OnDiscovery.sources()
            MulticastLock.ensure(context)
            net = withContext(Dispatchers.IO) { localNetwork(context) }
            delay(800)
        }
    }

    LaunchedEffect(notice) {
        if (notice != null) {
            delay(4500)
            notice = null
        }
    }

    Column(Modifier.fillMaxSize()) {
        TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Router",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )
        // Ventana de vista previa fija: no se mueve al recorrer el router.
        Column(
            Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp)
                .padding(top = 8.dp, bottom = 4.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                Text(
                    "Vista previa",
                    style = MaterialTheme.typography.titleMedium,
                    color = OnGlass.Text,
                    modifier = Modifier.weight(1f)
                )
                routes.indices.forEach { index ->
                    Spacer(Modifier.width(6.dp))
                    GlassChip(
                        "Salida ${index + 1}",
                        active == index,
                        accent = if (infos[index].running) ToolGreen else null
                    ) { active = index }
                }
            }
            Text(
                "Calidad reducida (proxy ON) · sigue a la salida elegida",
                style = MaterialTheme.typography.labelSmall,
                color = OnGlass.Muted
            )
            Box(
                Modifier
                    .fillMaxWidth()
                    .heightIn(max = 232.dp)
                    .clip(RoundedCornerShape(18.dp))
                    .background(Color.Black),
                contentAlignment = Alignment.Center
            ) {
                Box(Modifier.fillMaxWidth().aspectRatio(16f / 9f)) {
                    val bitmap = previewFrame
                    val tick = previewSeq
                    if (bitmap != null) {
                        AndroidView(
                            factory = { ctx -> OnVideoView(ctx) },
                            update = { view -> if (tick >= 0) view.setFrame(bitmap) },
                            modifier = Modifier.fillMaxSize()
                        )
                    } else {
                        Column(
                            Modifier.align(Alignment.Center).padding(16.dp),
                            horizontalAlignment = Alignment.CenterHorizontally,
                            verticalArrangement = Arrangement.spacedBy(4.dp)
                        ) {
                            Text("Sin señal", color = Color(0xFF6B7785))
                            Text(
                                if (previewSource == null) {
                                    "Tocá «Asignar» en una fuente para ponerla en la " +
                                        "salida ${active + 1}"
                                } else {
                                    "Conectando con ${previewSource.name}…"
                                },
                                fontSize = 10.sp,
                                color = OnGlass.Muted
                            )
                        }
                    }
                    StatusPill(
                        running = infos[active].running,
                        text = names[active].ifBlank { defaultRouteName(active) } +
                            if (infos[active].running) " · al aire" else " · en espera",
                        modifier = Modifier
                            .align(Alignment.TopStart)
                            .padding(8.dp)
                    )
                    Text(
                        "Salida ${active + 1} · " +
                            (previewSource?.name ?: "sin fuente") +
                            if (previewStats.width > 0) {
                                " · ${previewStats.width}×${previewStats.height} · " +
                                    "${String.format("%.1f", previewStats.fps)} fps · reducida"
                            } else {
                                ""
                            },
                        style = MaterialTheme.typography.labelSmall,
                        color = OnGlass.Muted,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier
                            .align(Alignment.BottomStart)
                            .padding(8.dp)
                            .clip(RoundedCornerShape(50))
                            .background(Color(0x99000000))
                            .padding(horizontal = 10.dp, vertical = 5.dp)
                    )
                }
            }
        }
        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 14.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            GlassPanel(title = "Salidas") {
                Text(
                    "Cada salida se anuncia en la red con su propio nombre ON y reemite " +
                        "la fuente asignada. Elegí una salida y tocá «Asignar» en una fuente:" +
                        " se cambia en caliente, sin que los receptores se desconecten.",
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
                routes.indices.forEach { index ->
                    val info = infos[index]
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(
                            "Salida ${index + 1}",
                            style = MaterialTheme.typography.labelLarge,
                            color = if (active == index) OnGlass.BlueBright else OnGlass.Text,
                            modifier = Modifier.weight(1f)
                        )
                        GlassChip(
                            if (active == index) "Elegida" else "Elegir",
                            active == index
                        ) { active = index }
                        Spacer(Modifier.width(6.dp))
                        GlassChip(
                            if (info.running) "Cortar" else "Al aire",
                            info.running,
                            enabled = chosen[index] != null,
                            accent = if (info.running) ToolGreen else null
                        ) {
                            val source = chosen[index]
                            if (info.running) stopRoute(index)
                            else if (source != null) startRoute(index, source, names[index])
                        }
                    }
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .glassSurface(
                                shape = RoundedCornerShape(14.dp),
                                fillAlpha = 0.08f,
                                elevation = 3
                            )
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Box(Modifier.weight(1f)) {
                            androidx.compose.foundation.text.BasicTextField(
                                value = names[index],
                                onValueChange = { value ->
                                    names[index] = value.replace("\t", " ").take(48)
                                    saveRouterRoutes(prefs, names, chosen)
                                },
                                singleLine = true,
                                textStyle = MaterialTheme.typography.bodyMedium.copy(
                                    color = OnGlass.Text,
                                    fontSize = 13.sp
                                ),
                                cursorBrush = androidx.compose.ui.graphics.SolidColor(
                                    OnGlass.BlueBright
                                )
                            )
                        }
                        Spacer(Modifier.width(8.dp))
                        Text(
                            if (info.running) "al aire" else "en espera",
                            style = MaterialTheme.typography.labelSmall,
                            color = if (info.running) ToolGreen else OnGlass.Muted
                        )
                    }
                    Text(
                        buildString {
                            append("Fuente: ")
                            append(info.source.ifBlank { "sin asignar" })
                            if (info.running && info.size.isNotBlank()) {
                                append(" · ").append(info.size)
                                append(" · ").append(String.format("%.1f", info.fps)).append(" fps")
                                append(" · ").append(String.format("%.1f", info.mbps)).append(" Mb/s")
                                append(" · ").append(info.connections).append(" receptor(es)")
                            }
                        },
                        style = MaterialTheme.typography.labelSmall,
                        color = OnGlass.Muted
                    )
                }
            }

            GlassPanel {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        "Fuentes en la red",
                        style = MaterialTheme.typography.titleMedium,
                        color = OnGlass.Text,
                        modifier = Modifier.weight(1f)
                    )
                    Text(
                        "a la salida ${active + 1}",
                        style = MaterialTheme.typography.labelSmall,
                        color = OnGlass.Muted
                    )
                }
                if (sources.isEmpty()) {
                    Text(
                        if (!net.local) {
                            "Estás en datos móviles: conectate a la misma red que la PC (Wi-Fi o cable) " +
                                "para ver sus fuentes ON."
                        } else {
                            "Buscando fuentes ON en " +
                                net.address.ifBlank { "la red local" } + "…"
                        },
                        style = MaterialTheme.typography.bodySmall,
                        color = OnGlass.Muted
                    )
                }
                sources.forEach { source ->
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .glassSurface(
                                shape = RoundedCornerShape(16.dp),
                                fillAlpha = 0.08f,
                                elevation = 4
                            )
                            .padding(horizontal = 12.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(Modifier.weight(1f)) {
                            Text(
                                source.name,
                                style = MaterialTheme.typography.bodyMedium,
                                color = OnGlass.Text,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                            Text(
                                if (chosen[active]?.fullName == source.fullName) {
                                    "ya está en la salida ${active + 1}"
                                } else {
                                    source.url
                                },
                                style = MaterialTheme.typography.labelSmall,
                                color = OnGlass.Muted,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                        }
                        TextButton(onClick = { assign(source) }) {
                            Text("Asignar", color = OnGlass.BlueBright)
                        }
                    }
                }
                Text(
                    net.label + " · multicast " +
                        if (net.multicast) "activo" else "apagado",
                    style = MaterialTheme.typography.labelSmall,
                    color = OnGlass.Muted
                )
            }
            notice?.let { message ->
                StatusPill(
                    running = false,
                    text = message,
                    modifier = Modifier.fillMaxWidth()
                )
            }
        }
    }
}

// -------------------------------------------------------------- cámara USB --

/** Cámaras USB (UVC) capturadas y emitidas como fuente ON. */
@Composable
private fun UvcTab(onMenu: () -> Unit) {
    val context = LocalContext.current
    val usbAction = remember { "${context.packageName}.USB_PERMISSION" }
    val source = remember { UvcOnSource(context.applicationContext) }
    var cameras by remember { mutableStateOf(emptyList<UvcCamera>()) }
    var active by remember { mutableStateOf<String?>(null) }
    var status by remember { mutableStateOf("Conecta una cámara USB al teléfono") }
    val preview = remember { UvcPreview() }
    val prefs = remember { context.getSharedPreferences("on_uvc", Context.MODE_PRIVATE) }
    // Altura pedida a la cámara: se guarda y se aplica al reabrir el flujo.
    var uvcHeight by remember { mutableIntStateOf(prefs.getInt("height", 720)) }

    // libuvc necesita el permiso de cámara además del de USB, así que se pide primero.
    val cameraPermission = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        if (!granted) {
            status = "Sin permiso de cámara no se puede abrir la USB: concédelo en Ajustes"
        }
    }

    fun ensureCameraPermission(): Boolean {
        val granted = ContextCompat.checkSelfPermission(context, Manifest.permission.CAMERA) ==
            PackageManager.PERMISSION_GRANTED
        if (!granted) {
            cameraPermission.launch(Manifest.permission.CAMERA)
            status = "Concede el permiso de cámara y vuelve a pulsar Emitir"
        }
        return granted
    }

    fun startCamera(target: UvcCamera) {
        if (!ensureCameraPermission()) return
        if (!target.hasPermission) {
            UvcCameras.requestPermission(context, target, usbAction)
            status = "Concede el permiso USB y vuelve a pulsar Emitir"
            return
        }
        source.onStatus = { status = it }
        val started = source.start(target, "ON For Android UVC (${target.product})", uvcHeight)
        active = if (started) target.deviceName else null
        if (!started) preview.clear()
        if (!started && status.isEmpty()) status = "No se pudo emitir la cámara"
    }

    DisposableEffect(Unit) {
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(receiverContext: Context?, intent: Intent?) {
                cameras = UvcCameras.list(context)
                val running = active
                if (running != null && cameras.none { it.deviceName == running }) {
                    source.stop()
                    active = null
                    preview.clear()
                    status = "La cámara se desconectó"
                }
            }
        }
        val filter = IntentFilter().apply {
            addAction(usbAction)
            addAction(UsbManager.ACTION_USB_DEVICE_ATTACHED)
            addAction(UsbManager.ACTION_USB_DEVICE_DETACHED)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            context.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED)
        } else {
            context.registerReceiver(receiver, filter)
        }
        source.onPreview = { rgba, width, height -> preview.submit(rgba, width, height) }
        cameras = UvcCameras.list(context)
        onDispose {
            runCatching { context.unregisterReceiver(receiver) }
            source.onPreview = null
            preview.clear()
            source.stop()
        }
    }

    // Con una sola cámara ya autorizada, la sección la abre sola: el monitor muestra
    // imagen y la fuente ON queda al aire sin pasos extra.
    LaunchedEffect(cameras) {
        val only = cameras.singleOrNull() ?: return@LaunchedEffect
        if (active != null || !only.hasPermission) return@LaunchedEffect
        startCamera(only)
    }

    Column(Modifier.fillMaxSize()) {
        TopBar(
            modifier = Modifier.windowInsetsPadding(WindowInsets.safeDrawing),
            trailing = {
                Text(
                    "Cámara USB",
                    style = MaterialTheme.typography.labelLarge,
                    color = OnGlass.Muted
                )
            },
            onMenu = onMenu
        )

        Row(
            Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState())
                .padding(horizontal = 14.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                "Resolución",
                style = MaterialTheme.typography.labelSmall,
                color = OnGlass.Muted
            )
            listOf(480, 576, 720, 1080).forEach { value ->
                GlassChip("${value}p", uvcHeight == value) {
                    if (uvcHeight != value) {
                        uvcHeight = value
                        prefs.edit().putInt("height", value).apply()
                        val current = cameras.firstOrNull { it.deviceName == active }
                        if (current != null) {
                            // Se reabre para negociar el nuevo tamaño con la cámara.
                            source.stop()
                            preview.clear()
                            startCamera(current)
                        }
                    }
                }
            }
            Text(
                "La cámara usa el tamaño más cercano que informe",
                style = MaterialTheme.typography.labelSmall,
                color = OnGlass.Muted
            )
        }

        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 14.dp, vertical = 12.dp),
            verticalArrangement = Arrangement.spacedBy(14.dp)
        ) {
            GlassPanel {
                Text(
                    "Monitor de vista previa",
                    style = MaterialTheme.typography.titleMedium,
                    color = OnGlass.Text
                )
                Text(
                    "El cuadro completo de la cámara USB, con su proporción y franjas negras " +
                        "si sobra espacio. Se activa al pulsar Emitir.",
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
                Box(
                    Modifier
                        .fillMaxWidth()
                        .aspectRatio(preview.aspect.coerceIn(0.4f, 3f))
                        .clip(RoundedCornerShape(14.dp))
                        .background(Color.Black),
                    contentAlignment = Alignment.Center
                ) {
                    val frame = preview.image
                    if (frame == null) {
                        Text(
                            if (active != null) {
                                "Esperando imagen de la cámara…"
                            } else {
                                "Sin vista previa"
                            },
                            style = MaterialTheme.typography.bodySmall,
                            color = OnGlass.Muted
                        )
                    } else {
                        Image(
                            bitmap = frame,
                            contentDescription = "Vista previa de la cámara USB",
                            modifier = Modifier.fillMaxSize(),
                            contentScale = ContentScale.Fit
                        )
                    }
                }
            }
            GlassPanel {
                Text(
                    "Cámaras USB (UVC)",
                    style = MaterialTheme.typography.titleMedium,
                    color = OnGlass.Text
                )
                Text(
                    "Captura con libuvc: sirve tanto para cámaras y capturadoras que emiten " +
                        "por endpoints isocronos como para las que sólo tienen bulk. libuvc " +
                        "negocia MJPEG (o YUY2) y entrega el cuadro ya en RGBA para ON.",
                    style = MaterialTheme.typography.bodySmall,
                    color = OnGlass.Muted
                )
                if (cameras.isEmpty()) {
                    Text(
                        "No hay cámaras UVC conectadas.",
                        style = MaterialTheme.typography.bodySmall,
                        color = OnGlass.Muted
                    )
                }
                cameras.forEach { camera ->
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .glassSurface(
                                shape = RoundedCornerShape(16.dp),
                                fillAlpha = 0.08f,
                                elevation = 4
                            )
                            .padding(horizontal = 12.dp, vertical = 8.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Column(Modifier.weight(1f)) {
                            Text(
                                camera.product,
                                style = MaterialTheme.typography.bodyMedium,
                                color = OnGlass.Text,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                            Text(
                                camera.label,
                                style = MaterialTheme.typography.labelSmall,
                                color = OnGlass.Muted,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis
                            )
                        }
                        GlassChip("Permiso", camera.hasPermission, true) {
                            if (!camera.hasPermission) {
                                if (!ensureCameraPermission()) {
                                    status = "Concede el permiso de cámara para capturar la USB"
                                } else {
                                    status = if (
                                        UvcCameras.requestPermission(context, camera, usbAction)
                                    ) {
                                        "Acepta el permiso USB para la cámara"
                                    } else {
                                        "No se pudo pedir el permiso USB"
                                    }
                                }
                            }
                        }
                        GlassChip(
                            if (active == camera.deviceName) "Detener" else "Emitir",
                            active == camera.deviceName,
                            true
                        ) {
                            if (active == camera.deviceName) {
                                source.stop()
                                active = null
                                preview.clear()
                                status = "Cámara detenida"
                            } else {
                                startCamera(camera)
                            }
                        }
                    }
                }
                StatusPill(running = active != null, text = status)
            }
        }
    }
}

/**
 * Monitor de vista previa de la cámara USB. Reduce cada cuadro a 640 px de ancho y
 * lo publica a 12 fps, así el hilo de captura no espera a la interfaz ni al dibujo.
 */
private class UvcPreview {

    var image by mutableStateOf<ImageBitmap?>(null)
        private set
    var aspect by mutableFloatStateOf(16f / 9f)
        private set

    private val main = Handler(Looper.getMainLooper())
    private var lastAt = 0L
    private var busy = false

    fun submit(rgba: ByteArray, width: Int, height: Int) {
        if (width <= 0 || height <= 0) return
        val now = SystemClock.uptimeMillis()
        if (busy || now - lastAt < PREVIEW_GAP_MS) return
        lastAt = now
        busy = true

        val scale = (PREVIEW_WIDTH / width.toFloat()).coerceAtMost(1f)
        val targetWidth = (width * scale).toInt().coerceAtLeast(2)
        val targetHeight = (height * scale).toInt().coerceAtLeast(2)
        val pixels = IntArray(targetWidth * targetHeight)
        for (y in 0 until targetHeight) {
            val sourceRow = (y * height / targetHeight) * width
            for (x in 0 until targetWidth) {
                val index = (sourceRow + x * width / targetWidth) * 4
                if (index + 3 >= rgba.size) continue
                val r = rgba[index].toInt() and 0xFF
                val g = rgba[index + 1].toInt() and 0xFF
                val b = rgba[index + 2].toInt() and 0xFF
                pixels[y * targetWidth + x] = (0xFF shl 24) or (r shl 16) or (g shl 8) or b
            }
        }
        val bitmap = runCatching {
            Bitmap.createBitmap(pixels, targetWidth, targetHeight, Bitmap.Config.ARGB_8888)
        }.getOrNull()
        val frameAspect = width.toFloat() / height

        main.post {
            busy = false
            if (bitmap != null) {
                image = bitmap.asImageBitmap()
                aspect = frameAspect
            }
        }
    }

    fun clear() {
        image = null
        busy = false
        lastAt = 0L
    }

    private companion object {
        const val PREVIEW_WIDTH = 640f
        const val PREVIEW_GAP_MS = 80L
    }
}

// ------------------------------------------------------- herramientas de monitor --

/** Guías de encuadre sobre la imagen recibida. */
@Composable
private fun GuidesOverlay(mode: Int) {
    if (mode == 0) return
    Canvas(Modifier.fillMaxSize()) {
        val lineColor = Color(0xB3FFFFFF)
        if (mode == 1) {
            for (index in 1..2) {
                drawLine(
                    lineColor,
                    Offset(size.width * index / 3f, 0f),
                    Offset(size.width * index / 3f, size.height),
                    strokeWidth = 2f
                )
                drawLine(
                    lineColor,
                    Offset(0f, size.height * index / 3f),
                    Offset(size.width, size.height * index / 3f),
                    strokeWidth = 2f
                )
            }
            drawLine(
                lineColor,
                Offset(size.width / 2 - 18f, size.height / 2),
                Offset(size.width / 2 + 18f, size.height / 2),
                strokeWidth = 2f
            )
            drawLine(
                lineColor,
                Offset(size.width / 2, size.height / 2 - 18f),
                Offset(size.width / 2, size.height / 2 + 18f),
                strokeWidth = 2f
            )
            val marginX = size.width * 0.05f
            val marginY = size.height * 0.05f
            drawRect(
                color = lineColor.copy(alpha = 0.6f),
                topLeft = Offset(marginX, marginY),
                size = Size(size.width - marginX * 2, size.height - marginY * 2),
                style = Stroke(width = 2f)
            )
        } else {
            val ratio = when (mode) {
                2 -> 2.39f
                3 -> 4f / 3f
                else -> 9f / 16f
            }
            val boxWidth: Float
            val boxHeight: Float
            if (size.width / size.height > ratio) {
                boxHeight = size.height
                boxWidth = size.height * ratio
            } else {
                boxWidth = size.width
                boxHeight = size.width / ratio
            }
            drawRect(
                color = lineColor,
                topLeft = Offset((size.width - boxWidth) / 2, (size.height - boxHeight) / 2),
                size = Size(boxWidth, boxHeight),
                style = Stroke(width = 2f)
            )
        }
    }
}

/** Medidor de nivel estéreo del audio recibido. */
@Composable
private fun LevelMeter(left: Float, right: Float, modifier: Modifier = Modifier) {
    Row(
        modifier,
        horizontalArrangement = Arrangement.spacedBy(4.dp),
        verticalAlignment = Alignment.Bottom
    ) {
        listOf(left, right).forEach { level ->
            val db = if (level <= 0.0005f) -60f else
                (20.0 * kotlin.math.log10(level.toDouble())).toFloat().coerceIn(-60f, 0f)
            val fraction = ((db + 60f) / 60f).coerceIn(0f, 1f)
            Box(
                Modifier
                    .width(6.dp)
                    .height(56.dp)
                    .clip(RoundedCornerShape(3.dp))
                    .background(Color(0x66000000))
            ) {
                Box(
                    Modifier
                        .align(Alignment.BottomCenter)
                        .fillMaxWidth()
                        .fillMaxHeight(fraction.coerceAtLeast(0.02f))
                        .background(if (db > -1f) Color(0xFFFF3B30) else Color(0xFF37D67A))
                )
            }
        }
    }
}

// ----------------------------------------------------------- transporte UI --

/** Iconos de transporte dibujados con Canvas: mismo trazo en todos los tamaños. */
private enum class TransportGlyph { PLAY, PAUSE, STOP, PREV, NEXT, LOOP }

@Composable
private fun TransportIcon(glyph: TransportGlyph, tint: Color, modifier: Modifier = Modifier) {
    Canvas(modifier) {
        val w = size.width
        val h = size.height
        val stroke = w * 0.11f
        when (glyph) {
            TransportGlyph.PLAY -> {
                val path = Path().apply {
                    moveTo(w * 0.3f, h * 0.12f)
                    lineTo(w * 0.88f, h * 0.5f)
                    lineTo(w * 0.3f, h * 0.88f)
                    close()
                }
                drawPath(path, tint)
            }

            TransportGlyph.PAUSE -> {
                val radius = CornerRadius(w * 0.05f)
                drawRoundRect(
                    tint,
                    topLeft = Offset(w * 0.22f, h * 0.12f),
                    size = Size(w * 0.18f, h * 0.76f),
                    cornerRadius = radius
                )
                drawRoundRect(
                    tint,
                    topLeft = Offset(w * 0.6f, h * 0.12f),
                    size = Size(w * 0.18f, h * 0.76f),
                    cornerRadius = radius
                )
            }

            TransportGlyph.STOP -> drawRoundRect(
                tint,
                topLeft = Offset(w * 0.2f, h * 0.2f),
                size = Size(w * 0.6f, h * 0.6f),
                cornerRadius = CornerRadius(w * 0.06f)
            )

            TransportGlyph.PREV -> {
                drawRect(tint, topLeft = Offset(w * 0.14f, h * 0.14f), size = Size(w * 0.1f, h * 0.72f))
                val path = Path().apply {
                    moveTo(w * 0.88f, h * 0.14f)
                    lineTo(w * 0.32f, h * 0.5f)
                    lineTo(w * 0.88f, h * 0.86f)
                    close()
                }
                drawPath(path, tint)
            }

            TransportGlyph.NEXT -> {
                val path = Path().apply {
                    moveTo(w * 0.12f, h * 0.14f)
                    lineTo(w * 0.68f, h * 0.5f)
                    lineTo(w * 0.12f, h * 0.86f)
                    close()
                }
                drawPath(path, tint)
                drawRect(tint, topLeft = Offset(w * 0.76f, h * 0.14f), size = Size(w * 0.1f, h * 0.72f))
            }

            TransportGlyph.LOOP -> {
                drawArc(
                    color = tint,
                    startAngle = 35f,
                    sweepAngle = 285f,
                    useCenter = false,
                    topLeft = Offset(w * 0.14f, h * 0.16f),
                    size = Size(w * 0.72f, h * 0.68f),
                    style = Stroke(width = stroke, cap = StrokeCap.Round)
                )
                val head = Path().apply {
                    moveTo(w * 0.6f, h * 0.05f)
                    lineTo(w * 0.94f, h * 0.19f)
                    lineTo(w * 0.58f, h * 0.33f)
                    close()
                }
                drawPath(head, tint)
            }
        }
    }
}

/** Botón redondo del transporte, al estilo de un reproductor de vídeo. */
@Composable
private fun TransportButton(
    glyph: TransportGlyph,
    description: String,
    enabled: Boolean = true,
    active: Boolean = false,
    primary: Boolean = false,
    onClick: () -> Unit
) {
    val tint = when {
        !enabled -> OnGlass.Muted.copy(alpha = 0.35f)
        primary -> Color(0xFF08131F)
        active -> OnGlass.BlueBright
        else -> OnGlass.Text
    }
    val fill = when {
        !enabled -> Color(0x14FFFFFF)
        primary -> OnGlass.BlueBright
        active -> Color(0x332E7BFF)
        else -> Color(0x22FFFFFF)
    }
    Box(
        Modifier
            .size(if (primary) 54.dp else 44.dp)
            .clip(CircleShape)
            .background(fill)
            .semantics { contentDescription = description }
            .clickable(enabled = enabled) { onClick() },
        contentAlignment = Alignment.Center
    ) {
        TransportIcon(
            glyph = glyph,
            tint = tint,
            modifier = Modifier.size(if (primary) 24.dp else 19.dp)
        )
    }
}
