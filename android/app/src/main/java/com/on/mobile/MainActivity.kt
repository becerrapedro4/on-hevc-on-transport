package com.on.mobile

import android.Manifest
import android.app.Activity
import android.content.Intent
import android.content.pm.PackageManager
import android.media.projection.MediaProjectionManager
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.Surface
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.widget.ArrayAdapter
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.RadioButton
import android.widget.Spinner
import android.widget.TextView
import android.widget.Toast
import java.net.Inet4Address
import java.net.NetworkInterface

class MainActivity : Activity() {

    companion object {
        private const val REQ_PERMISSIONS = 100
        private const val REQ_PROJECTION = 101
    }

    private lateinit var radioSender: RadioButton
    private lateinit var radioReceiver: RadioButton
    private lateinit var ipField: EditText
    private lateinit var portField: EditText
    private lateinit var profileRow: LinearLayout
    private lateinit var profileSpinner: Spinner
    private lateinit var startButton: Button
    private lateinit var stopButton: Button
    private lateinit var surfaceView: SurfaceView
    private lateinit var statusText: TextView

    private var receiver: ReceiverEngine? = null
    private var pendingSender: SenderConfig? = null
    private var pendingReceiverPort = 0
    private val ui = Handler(Looper.getMainLooper())

    private val refresh = object : Runnable {
        override fun run() {
            if (radioSender.isChecked && CaptureService.running) {
                statusText.text = CaptureService.status
            }
            // The receiver needs a valid Surface; if the user pressed Iniciar
            // before the view was created, start it as soon as it exists.
            if (pendingReceiverPort != 0 && receiver == null &&
                surfaceView.holder.surface.isValid
            ) {
                val port = pendingReceiverPort
                pendingReceiverPort = 0
                startReceiver(surfaceView.holder.surface, port)
            }
            updateButtons()
            ui.postDelayed(this, 500)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        radioSender = findViewById(R.id.radioSender)
        radioReceiver = findViewById(R.id.radioReceiver)
        ipField = findViewById(R.id.ipField)
        portField = findViewById(R.id.portField)
        profileRow = findViewById(R.id.profileRow)
        profileSpinner = findViewById(R.id.profileSpinner)
        startButton = findViewById(R.id.startButton)
        stopButton = findViewById(R.id.stopButton)
        surfaceView = findViewById(R.id.surfaceView)
        statusText = findViewById(R.id.statusText)

        // The desktop tools broadcast by default; the phone does the same so a
        // receiver on the LAN finds it without typing an address.
        ipField.setText(OnSender.BROADCAST)
        portField.setText(OnProtocol.DEFAULT_PORT.toString())
        profileSpinner.adapter = ArrayAdapter(
            this,
            android.R.layout.simple_spinner_dropdown_item,
            OnProfile.entries.map { it.label }
        )
        profileSpinner.setSelection(OnProfile.P1080_30.ordinal)

        radioSender.isChecked = true
        surfaceView.visibility = View.GONE

        startButton.setOnClickListener { startRequested() }
        stopButton.setOnClickListener { stopEverything() }

        radioSender.setOnCheckedChangeListener { _, checked -> if (checked) updateMode() }
        radioReceiver.setOnCheckedChangeListener { _, checked -> if (checked) updateMode() }

        surfaceView.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(holder: SurfaceHolder) {
                if (pendingReceiverPort != 0) {
                    val port = pendingReceiverPort
                    pendingReceiverPort = 0
                    startReceiver(holder.surface, port)
                }
            }

            override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}

            override fun surfaceDestroyed(holder: SurfaceHolder) {
                receiver?.release()
                receiver = null
            }
        })

        updateMode()
        updateButtons()
    }

    override fun onResume() {
        super.onResume()
        ui.post(refresh)
        if (CaptureService.running) {
            statusText.text = CaptureService.status
        }
    }

    override fun onPause() {
        super.onPause()
        ui.removeCallbacks(refresh)
    }

    private fun updateMode() {
        val sender = radioSender.isChecked
        profileRow.visibility = if (sender) View.VISIBLE else View.INVISIBLE
        // The address field is the destination of the sender only: a receiver
        // cannot "connect" to an IP, the remote has to target this device.
        ipField.visibility = if (sender) View.VISIBLE else View.GONE
        surfaceView.visibility = if (sender) View.GONE else View.VISIBLE
        if (!sender && receiver == null) {
            statusText.text = receiverHint()
        }
    }

    /** This device's Wi-Fi IPv4 address, so the peer can be pointed at it. */
    private fun localIpv4(): String? {
        try {
            for (nif in NetworkInterface.getNetworkInterfaces()) {
                if (!nif.isUp || nif.isLoopback) continue
                for (address in nif.inetAddresses) {
                    if (address is Inet4Address && !address.isLoopbackAddress) {
                        val ip = address.hostAddress ?: continue
                        if (!ip.startsWith("169.254.")) return ip
                    }
                }
            }
        } catch (_: Exception) {
        }
        return null
    }

    private fun receiverHint(): String {
        val port = portField.text.toString().toIntOrNull() ?: OnProtocol.DEFAULT_PORT
        val ip = localIpv4() ?: "sin IPv4"
        return getString(R.string.receiver_hint, ip, port)
    }

    private fun updateButtons() {
        val active = CaptureService.running || receiver != null
        startButton.isEnabled = !active
        stopButton.isEnabled = active
    }

    private fun startRequested() {
        val port = portField.text.toString().toIntOrNull() ?: OnProtocol.DEFAULT_PORT
        if (radioSender.isChecked) {
            val host = ipField.text.toString().trim()
            if (host.isEmpty()) {
                toast("Ingresá la IP del receptor o 255.255.255.255")
                return
            }
            // Any unicast IPv4 or a broadcast (255.255.255.255, x.y.z.255) is a
            // valid destination: the sender switches to SO_BROADCAST for those.
            if (!isValidIpv4(host)) {
                toast("Dirección IPv4 inválida: $host")
                return
            }
            pendingSender = SenderConfig(
                host,
                port,
                OnProfile.fromIndex(profileSpinner.selectedItemPosition)
            )
            if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) !=
                PackageManager.PERMISSION_GRANTED
            ) {
                requestPermissions(
                    arrayOf(
                        Manifest.permission.RECORD_AUDIO,
                        Manifest.permission.POST_NOTIFICATIONS
                    ),
                    REQ_PERMISSIONS
                )
                return
            }
            requestProjection()
        } else {
            pendingReceiverPort = port
            val surface = surfaceView.holder.surface
            if (surface.isValid) {
                pendingReceiverPort = 0
                startReceiver(surface, port)
            } else {
                statusText.text = "Preparando vista de video..."
            }
        }
    }

    override fun onRequestPermissionsResult(
        requestCode: Int,
        permissions: Array<out String>,
        grantResults: IntArray
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == REQ_PERMISSIONS) {
            // Audio capture is optional; the sender still works without it.
            requestProjection()
        }
    }

    private fun requestProjection() {
        val manager = getSystemService(MediaProjectionManager::class.java)
        startActivityForResult(manager.createScreenCaptureIntent(), REQ_PROJECTION)
    }

    @Deprecated("Platform activity result API")
    override fun onActivityResult(requestCode: Int, resultCode: Int, data: Intent?) {
        super.onActivityResult(requestCode, resultCode, data)
        if (requestCode != REQ_PROJECTION || resultCode != RESULT_OK || data == null) {
            statusText.text = "Captura de pantalla cancelada"
            return
        }
        val config = pendingSender ?: return
        val serviceIntent = Intent(this, CaptureService::class.java).apply {
            action = CaptureService.ACTION_START
            putExtra(CaptureService.EXTRA_RESULT_CODE, resultCode)
            putExtra(CaptureService.EXTRA_RESULT_DATA, data)
            putExtra(CaptureService.EXTRA_HOST, config.host)
            putExtra(CaptureService.EXTRA_PORT, config.port)
            putExtra(CaptureService.EXTRA_PROFILE, config.profile.ordinal)
        }
        startForegroundService(serviceIntent)
        statusText.text = "Iniciando captura y envío a ${config.host}:${config.port}..."
        ui.postDelayed({ updateButtons() }, 300)
    }

    private fun startReceiver(surface: Surface, port: Int) {
        if (receiver != null) return
        val engine = ReceiverEngine(port, surface) { message ->
            runOnUiThread { statusText.text = message }
        }
        if (engine.start()) {
            receiver = engine
            statusText.text = receiverHint()
            toast(receiverHint().replace("\n", " "))
        } else {
            engine.release()
        }
        updateButtons()
    }

    private fun stopEverything() {
        receiver?.release()
        receiver = null
        startService(Intent(this, CaptureService::class.java).setAction(CaptureService.ACTION_STOP))
        pendingSender = null
        pendingReceiverPort = 0
        CaptureService.status = "Detenido"
        statusText.text = "Detenido"
        updateButtons()
    }

    override fun onDestroy() {
        super.onDestroy()
        ui.removeCallbacks(refresh)
        receiver?.release()
        receiver = null
    }

    private fun isValidIpv4(host: String): Boolean {
        val parts = host.split(".")
        if (parts.size != 4) return false
        return parts.all { part ->
            val value = part.toIntOrNull()
            value != null && value in 0..255 && (part.length == 1 || !part.startsWith("0"))
        }
    }

    private fun toast(message: String) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show()
    }
}
