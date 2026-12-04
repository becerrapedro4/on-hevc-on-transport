package com.on.mobile

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.content.pm.ServiceInfo
import android.media.projection.MediaProjectionManager
import android.os.IBinder

/**
 * Foreground service required for MediaProjection since Android 10: the
 * projection and the sender live here so screen capture keeps running while
 * the user switches apps.
 */
class CaptureService : Service() {

    companion object {
        const val ACTION_START = "com.on.mobile.action.START"
        const val ACTION_STOP = "com.on.mobile.action.STOP"

        const val EXTRA_RESULT_CODE = "resultCode"
        const val EXTRA_RESULT_DATA = "resultData"
        const val EXTRA_HOST = "host"
        const val EXTRA_PORT = "port"
        const val EXTRA_PROFILE = "profile"

        private const val CHANNEL_ID = "on_capture"
        private const val NOTIFICATION_ID = 41

        @Volatile var status: String = ""
        @Volatile var running: Boolean = false
    }

    private var engine: SenderEngine? = null
    private var projectionManager: MediaProjectionManager? = null

    override fun onCreate() {
        super.onCreate()
        createChannel()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        when (intent?.action) {
            ACTION_STOP -> {
                stopEngine()
                stopSelf()
                return START_NOT_STICKY
            }

            ACTION_START -> {
                startForeground(
                    NOTIFICATION_ID,
                    buildNotification("Preparando captura de pantalla..."),
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION
                )

                val resultCode = intent.getIntExtra(EXTRA_RESULT_CODE, 0)
                @Suppress("DEPRECATION")
                val resultData = intent.getParcelableExtra<Intent>(EXTRA_RESULT_DATA)
                val host = intent.getStringExtra(EXTRA_HOST) ?: "127.0.0.1"
                val port = intent.getIntExtra(EXTRA_PORT, OnProtocol.DEFAULT_PORT)
                val profile = OnProfile.fromIndex(intent.getIntExtra(EXTRA_PROFILE, 0))

                if (resultData == null) {
                    status = "ERROR: falta el consentimiento de MediaProjection"
                    stopSelf()
                    return START_NOT_STICKY
                }

                val manager = getSystemService(MediaProjectionManager::class.java)
                projectionManager = manager
                val projection = try {
                    manager.getMediaProjection(resultCode, resultData)
                } catch (error: Exception) {
                    null
                }

                if (projection == null) {
                    status = "ERROR: MediaProjection rechazado por el sistema"
                    stopSelf()
                    return START_NOT_STICKY
                }

                val sender = SenderEngine(
                    projection,
                    resources.displayMetrics.densityDpi,
                    SenderConfig(host, port, profile),
                    { message -> publish(message) }
                )
                engine = sender
                if (sender.start()) {
                    running = true
                    publish("Captura iniciada")
                } else {
                    sender.release()
                    engine = null
                    stopSelf()
                }
                return START_NOT_STICKY
            }
        }
        return START_NOT_STICKY
    }

    private fun publish(message: String) {
        status = message
        val manager = getSystemService(NotificationManager::class.java)
        try {
            manager.notify(NOTIFICATION_ID, buildNotification(message))
        } catch (_: Exception) {
        }
    }

    private fun stopEngine() {
        running = false
        engine?.release()
        engine = null
        status = "Detenido"
    }

    override fun onDestroy() {
        stopEngine()
        super.onDestroy()
    }

    private fun createChannel() {
        val manager = getSystemService(NotificationManager::class.java)
        val channel = NotificationChannel(
            CHANNEL_ID,
            getString(R.string.capture_channel),
            NotificationManager.IMPORTANCE_LOW
        )
        channel.description = getString(R.string.capture_channel_description)
        manager.createNotificationChannel(channel)
    }

    private fun buildNotification(text: String): Notification {
        val open = PendingIntent.getActivity(
            this,
            0,
            Intent(this, com.on.mobile.MainActivity::class.java),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val stop = PendingIntent.getService(
            this,
            1,
            Intent(this, CaptureService::class.java).setAction(ACTION_STOP),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        return Notification.Builder(this, CHANNEL_ID)
            .setContentTitle(getString(R.string.app_name))
            .setContentText(text)
            .setSmallIcon(android.R.drawable.presence_video_online)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setContentIntent(open)
            .addAction(
                Notification.Action.Builder(
                    null,
                    getString(R.string.stop),
                    stop
                ).build()
            )
            .build()
    }
}
