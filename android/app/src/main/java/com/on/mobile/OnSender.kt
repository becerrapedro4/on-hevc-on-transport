package com.on.mobile

import android.hardware.display.DisplayManager
import android.hardware.display.VirtualDisplay
import android.media.projection.MediaProjection
import android.os.Handler
import android.os.Looper
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.max

/** SenderConfig holds the destination and encoding profile for the sender. */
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
class OnSender(
    host: String,
    private val port: Int,
    private val sessionInfo: () -> OnProtocol.SessionInfo
) {
    private val remote = java.net.InetSocketAddress(java.net.InetAddress.getByName(host), port)
    private val socket = java.net.DatagramSocket()
    private val sendLock = Any()

    @Volatile private var running = false
    private var controlThread: Thread? = null

    private var seq = 0L          // video sequence counter
    private var audioSeq = 0L     // audio sequence counter (separate from video!)
    private var videoFrameId = 0
    private var audioFrameId = 0
    private var pingSeq = 0L
    private val pendingPings = java.util.HashMap<Long, Long>()

    @Volatile private var rttMs = 0.0
    @Volatile private var bytesSent = 0L
    @Volatile private var fragmentsSent = 0L
    @Volatile private var videoFrames = 0L
    @Volatile private var audioFrames = 0L

    private var lastPingMs = 0L
    private var lastSessionMs = 0L
    private var lastStatsMs = 0L
    private var lastStatsBytes = 0L
    private var statsFrames = 0L
    private var statsBytes = 0L
    private var lastVideoFrames = 0L

    val localPort: Int get() = socket.localPort

    fun start() {
        if (running) return
        running = true
        lastStatsMs = java.lang.SystemClock.elapsedRealtime()
        controlThread = Thread({ controlLoop() }, "on-sender-control").also {
            it.isDaemon = true
            it.start()
        }
    }

    fun sendVideo(accessUnit: ByteArray, keyframe: Boolean, ptsMs: Long) {
        if (accessUnit.isEmpty()) return
        sendAccessUnit(
            OnProtocol.STREAM_VIDEO,
            accessUnit,
            keyframe,
            ptsMs,
            isVideo = true
        )
    }

    fun sendAudio(opusPacket: ByteArray, ptsMs: Long) {
        if (opusPacket.isEmpty()) return
        sendAccessUnit(
            OnProtocol.STREAM_AUDIO,
            opusPacket,
            true,
            ptsMs,
            isVideo = false
        )
    }

    private fun sendAccessUnit(
        streamId: Int,
        data: ByteArray,
        keyframe: Boolean,
        ptsMs: Long,
        isVideo: Boolean
    ) {
        val count = max(1, (data.size + OnProtocol.MAX_CHUNK - 1) / OnProtocol.MAX_CHUNK)
        val flags = if (keyframe) OnProtocol.FLAG_KEYFRAME else 0
        val frameId = if (isVideo) videoFrameId else audioFrameId

        val datagram = ByteArray(OnProtocol.HEADER_SIZE + OnProtocol.MAX_PAYLOAD)
        for (index in 0 until count) {
            val offset = index * OnProtocol.MAX_CHUNK
            val chunk = minOf(OnProtocol.MAX_CHUNK, data.size - offset)
            val payloadSize = OnProtocol.FRAGMENT_HEADER_SIZE + chunk

            val fragHeader = OnProtocol.buildFragmentHeader(index, count, data.size, flags)
            System.arraycopy(fragHeader, 0, datagram, OnProtocol.HEADER_SIZE, OnProtocol.FRAGMENT_HEADER_SIZE)
            System.arraycopy(data, offset, datagram, OnProtocol.HEADER_SIZE + OnProtocol.FRAGMENT_HEADER_SIZE, chunk)

            val header = OnProtocol.buildHeader(
                OnProtocol.TYPE_DATA,
                streamId,
                frameId,
                if (isVideo) seq else audioSeq,
                ptsMs,
                payloadSize
            )
            System.arraycopy(header, 0, datagram, 0, OnProtocol.HEADER_SIZE)

            try {
                synchronized(sendLock) {
                    socket.send(
                        java.net.DatagramPacket(
                            datagram,
                            OnProtocol.HEADER_SIZE + payloadSize,
                            remote.address,
                            port
                        )
                    )
                }
                if (isVideo) fragmentsSent++ else audioFrames++  // simplified for brevity
            } catch (_: Exception) {
                // A dropped datagram is handled by the receiver's loss counters.
            }
            if (isVideo) seq++ else audioSeq++
        }

        if (isVideo) {
            videoFrameId = (videoFrameId + 1) and OnProtocol.FRAME_ID_MASK
            videoFrames++
            statsBytes += data.size
        } else {
            audioFrameId = (audioFrameId + 1) and OnProtocol.FRAME_ID_MASK
            audioFrames++
        }
    }

    private fun sendPing(now: Long) {
        val header = OnProtocol.buildHeader(
            OnProtocol.TYPE_HEARTBEAT,
            1,
            pingSeq.toInt(),
            pingSeq,
            now,
            1
        )
        val datagram = ByteArray(OnProtocol.HEADER_SIZE + 1)
        System.arraycopy(header, 0, datagram, 0, OnProtocol.HEADER_SIZE)
        datagram[OnProtocol.HEADER_SIZE] = OnProtocol.HEARTBEAT_REQUEST.toByte()
        synchronized(pendingPings) { pendingPings[pingSeq] = now }
        pingSeq++
        sendRaw(datagram)
    }

    private fun sendSessionInit() {
        val info = sessionInfo()
        val payload = OnProtocol.buildSessionInfo(info)
        val header = OnProtocol.buildHeader(
            OnProtocol.TYPE_SESSION_INIT,
            1,
            0,
            seq++,
            java.lang.SystemClock.elapsedRealtime(),
            payload.size
        )
        val datagram = ByteArray(OnProtocol.HEADER_SIZE + payload.size)
        System.arraycopy(header, 0, datagram, 0, OnProtocol.HEADER_SIZE)
        System.arraycopy(payload, 0, datagram, OnProtocol.HEADER_SIZE, payload.size)
        sendRaw(datagram)
    }

    private fun sendRaw(datagram: ByteArray) {
        try {
            synchronized(sendLock) {
                socket.send(java.net.DatagramPacket(datagram, datagram.size, remote.address, port))
            }
        } catch (_: Exception) {
        }
    }

    private fun controlLoop() {
        val buffer = ByteArray(1500)
        socket.soTimeout = 100
        while (running) {
            try {
                val packet = DatagramPacket(buffer, buffer.size)
                socket.receive(packet)
                val header = OnProtocol.parseHeader(packet.data, packet.offset, packet.length)
                if (header != null && header.type == OnProtocol.TYPE_HEARTBEAT &&
                    header.payloadLength >= 1
                ) {
                    val kind = packet.data[packet.offset + OnProtocol.HEADER_SIZE].toInt() and 0xFF
                    if (kind == OnProtocol.HEARTBEAT_REPLY) {
                        val sentAt = synchronized(pendingPings) { pendingPings.remove(header.seqNum) }
                        if (sentAt != null) {
                            rttMs = (java.lang.SystemClock.elapsedRealtime() - sentAt).toDouble()
                        }
                    } else if (kind == OnProtocol.HEARTBEAT_REQUEST) {
                        val reply = OnProtocol.buildHeader(
                            OnProtocol.TYPE_HEARTBEAT,
                            header.streamId,
                            header.frameId,
                            header.seqNum,
                            header.timestampMs,
                            1
                        )
                        val datagram = ByteArray(OnProtocol.HEADER_SIZE + 1)
                        System.arraycopy(reply, 0, datagram, 0, OnProtocol.HEADER_SIZE)
                        datagram[OnProtocol.HEADER_SIZE] = OnProtocol.HEARTBEAT_REPLY.toByte()
                        try {
                            synchronized(sendLock) {
                                socket.send(
                                    java.net.DatagramPacket(
                                        datagram,
                                        datagram.size,
                                        packet.address,
                                        packet.port
                                    )
                                )
                            }
                        } catch (_: Exception) {
                        }
                    }
                }
            } catch (_: SocketTimeoutException) {
            } catch (_: SocketException) {
                break
            } catch (_: Exception) {
            }

            val now = java.lang.SystemClock.elapsedRealtime()
            if (now - lastPingMs >= 500) {
                sendPing(now)
                lastPingMs = now
            }
            if (now - lastSessionMs >= 1000) {
                sendSessionInit()
                lastSessionMs = now
            }
        }
    }

    /** Per-second snapshot used by the UI. */
    fun stats(): OnLinkStats {
        val now = java.lang.SystemClock.elapsedRealtime()
        val elapsed = now - lastStatsMs
        if (elapsed < 1000) {
            return OnLinkStats(
                rttMs = rttMs,
                frames = videoFrames
            )
        }
        val bytes = statsBytes
        val fps = (videoFrames - lastVideoFrames) * 1000.0 / elapsed
        val megabits = (bytes - lastStatsBytes) * 8.0 * 1000.0 / elapsed / 1_000_000.0
        lastStatsMs = now
        lastStatsBytes = bytes
        lastVideoFrames = videoFrames
        return OnLinkStats(fps = fps, megabits = megabits, rttMs = rttMs, frames = videoFrames)
    }

    fun close() {
        running = false
        try {
            socket.close()
        } catch (_: Exception) {
        }
        controlThread?.join(500)
        controlThread = null
    }
}

/** ON receiver: reassembles fragmented access units, answers heartbeats and reports loss/bitrate/RTT statistics. */
class OnReceiver(
    private val port: Int,
    private val onVideo: (ByteArray) -> Unit,
    private val onAudio: (ByteArray) -> Unit,
    private val onSession: (OnProtocol.SessionInfo) -> Unit,
    private val onStats: (OnLinkStats) -> Unit
) {
    private val socket = java.net.DatagramSocket(null)

    @Volatile private var running = false
    private var thread: Thread? = null

    private val pending = java.util.LinkedHashMap<Long, Assembly>()
    private val assembliesLock = Any()

    @Volatile private var needKeyframe = true
    private var peer: java.net.InetSocketAddress? = null

    private var pingSeq = 0L
    private val pendingPings = java.util.HashMap<Long, Long>()
    @Volatile private var rttMs = 0.0

    private var fragmentsExpected = 0L
    private var fragmentsReceived = 0L
    private var incompleteFrames = 0L
    private var framesCompleted = 0L
    private var bytesReceived = 0L

    private var lastStatsMs = 0L
    private var lastStatsBytes = 0L
    private var lastStatsFrames = 0L
    private var lastLossExpected = 0L
    private var lastLossReceived = 0L
    private var lastPingMs = 0L

    private class Assembly(
        val count: Int,
        val frameSize: Int,
        val captureTs: Long,
        val keyframe: Boolean,
        val firstMs: Long
    ) {
        val data = ByteArray(frameSize)
        val have = BooleanArray(count)
        var got = 0
    }

    fun start() {
        if (running) return
        try {
            socket.reuseAddress = true
            socket.bind(java.net.InetSocketAddress(port))
            socket.soTimeout = 20
        } catch (error: Exception) {
            throw IllegalStateException("No se pudo abrir UDP $port: ${error.message}", error)
        }
        running = true
        lastStatsMs = java.lang.SystemClock.elapsedRealtime()
        thread = Thread({ receiveLoop() }, "on-receiver").also {
            it.isDaemon = true
            it.start()
        }
    }

    private fun receiveLoop() {
        val buffer = ByteArray(2048)
        while (running) {
            val packet = DatagramPacket(buffer, buffer.size)
            try {
                socket.receive(packet)
            } catch (_: SocketTimeoutException) {
                sweep()
                publishStatsIfDue()
                continue
            } catch (_: SocketException) {
                break
            } catch (_: Exception) {
                continue
            }

            val header = OnProtocol.parseHeader(packet.data, packet.offset, packet.length)
            if (header == null) continue
            peer = java.net.InetSocketAddress(packet.address, packet.port)

            when (header.type) {
                OnProtocol.TYPE_DATA -> handleData(header, packet)
                OnProtocol.TYPE_SESSION_INIT -> {
                    val payload = packet.data.copyOfRange(
                        packet.offset + OnProtocol.HEADER_SIZE,
                        packet.offset + packet.length
                    )
                    OnProtocol.parseSessionInfo(payload)?.let(onSession)
                }
                OnProtocol.TYPE_HEARTBEAT -> handleHeartbeat(header, packet)
            }

            publishStatsIfDue()
        }
    }

    private fun handleData(header: OnProtocol.Header, packet: DatagramPacket) {
        if (header.payloadLength < OnProtocol.FRAGMENT_HEADER_SIZE) return
        val frag = OnProtocol.parseFragmentHeader(packet.data, packet.offset + OnProtocol.HEADER_SIZE)
        if (frag.count == 0 || frag.index >= frag.count || frag.frameSize <= 0 ||
            frag.frameSize > OnProtocol.MAX_FRAME_SIZE
        ) {
            return
        }
        val chunkSize = header.payloadLength - OnProtocol.FRAGMENT_HEADER_SIZE
        val offset = frag.index * OnProtocol.MAX_CHUNK
        if (offset >= frag.frameSize || chunkSize > frag.frameSize - offset) return

        val now = java.lang.SystemClock.elapsedRealtime()
        val key = (header.streamId.toLong() shl 32) or header.frameId.toLong()

        synchronized(assembliesLock) {
            val assembly = pending.getOrPut(key) {
                Assembly(frag.count, frag.frameSize, header.timestampMs,
                    (frag.flags and OnProtocol.FLAG_KEYFRAME) != 0, now)
            }
            if (assembly.count != frag.count || assembly.frameSize != frag.frameSize) return
            if (assembly.have[frag.index]) return

            System.arraycopy(
                packet.data,
                packet.offset + OnProtocol.HEADER_SIZE + OnProtocol.FRAGMENT_HEADER_SIZE,
                assembly.data,
                offset,
                chunkSize
            )
            assembly.have[frag.index] = true
            assembly.got++
            bytesReceived += chunkSize.toLong()

            if (assembly.got == assembly.count) {
                pending.remove(key)
                deliver(header.streamId, assembly)
            }
        }
    }

    private fun deliver(streamId: Int, assembly: Assembly) {
        fragmentsExpected += assembly.count
        fragmentsReceived += assembly.count
        when (streamId) {
            OnProtocol.STREAM_AUDIO -> onAudio(assembly.data)
            OnProtocol.STREAM_VIDEO -> {
                if (needKeyframe) {
                    if (!assembly.keyframe) return
                    needKeyframe = false
                }
                framesCompleted++
                onVideo(assembly.data)
            }
        }
    }

    private fun handleHeartbeat(header: OnProtocol.Header, packet: DatagramPacket) {
        if (header.payloadLength < 1) return
        val kind = packet.data[packet.offset + OnProtocol.HEADER_SIZE].toInt() and 0xFF
        if (kind == OnProtocol.HEARTBEAT_REQUEST) {
            val reply = OnProtocol.buildHeader(
                OnProtocol.TYPE_HEARTBEAT,
                header.streamId,
                header.frameId,
                header.seqNum,
                header.timestampMs,
                1
            )
            val datagram = ByteArray(OnProtocol.HEADER_SIZE + 1)
            System.arraycopy(reply, 0, datagram, 0, OnProtocol.HEADER_SIZE)
            datagram[OnProtocol.HEADER_SIZE] = OnProtocol.HEARTBEAT_REPLY.toByte()
            sendTo(packet.address, packet.port, datagram)
        } else if (kind == OnProtocol.HEARTBEAT_REPLY) {
            synchronized(pendingPings) {
                val sentAt = pendingPings.remove(header.seqNum) ?: return
                rttMs = (java.lang.SystemClock.elapsedRealtime() - sentAt).toDouble()
            }
        }
    }

    private fun sweep() {
        val now = java.lang.SystemClock.elapsedRealtime()
        synchronized(assembliesLock) {
            val iterator = pending.entries.iterator()
            while (iterator.hasNext()) {
                val entry = iterator.next()
                val assembly = entry.value
                if (now - assembly.firstMs > 100) {
                    iterator.remove()
                    if (entry.key ushr 32 == OnProtocol.STREAM_VIDEO.toLong()) {
                        incompleteFrames++
                        needKeyframe = true
                    }
                    fragmentsExpected += assembly.count
                    fragmentsReceived += assembly.got
                }
            }
        }

        if (now - lastPingMs >= 1000) {
            val target = peer
            if (target != null) {
                val header = OnProtocol.buildHeader(
                    OnProtocol.TYPE_HEARTBEAT,
                    1,
                    pingSeq.toInt(),
                    pingSeq,
                    now,
                    1
                )
                val datagram = ByteArray(OnProtocol.HEADER_SIZE + 1)
                System.arraycopy(header, 0, datagram, 0, OnProtocol.HEADER_SIZE)
                datagram[OnProtocol.HEADER_SIZE] = OnProtocol.HEARTBEAT_REQUEST.toByte()
                synchronized(pendingPings) { pendingPings[pingSeq] = now }
                pingSeq++
                sendTo(target.address, target.port, datagram)
            }
            lastPingMs = now
        }
    }

    private fun publishStatsIfDue() {
        val now = java.lang.SystemClock.elapsedRealtime()
        val elapsed = now - lastStatsMs
        if (elapsed < 1000) return

        val bytes = bytesReceived
        val fps = (framesCompleted - lastStatsFrames) * 1000.0 / elapsed
        val megabits = (bytes - lastStatsBytes) * 8.0 * 1000.0 / elapsed / 1_000_000.0

        val expectedWindow = fragmentsExpected - lastLossExpected
        val receivedWindow = fragmentsReceived - lastLossReceived
        val loss = if (expectedWindow > 0) {
            (1.0 - receivedWindow.toDouble() / expectedWindow.toDouble()).coerceIn(0.0, 1.0) * 100.0
        } else {
            0.0
        }

        lastStatsMs = now
        lastStatsBytes = bytes
        lastStatsFrames = framesCompleted
        lastLossExpected = fragmentsExpected
        lastLossReceived = fragmentsReceived

        onStats(
            OnLinkStats(
                fps = fps,
                megabits = megabits,
                rttMs = rttMs,
                lossPercent = loss,
                incompleteFrames = incompleteFrames,
                frames = framesCompleted
            )
        )
    }

    private fun sendTo(address: java.net.InetAddress, targetPort: Int, datagram: ByteArray) {
        try {
            socket.send(java.net.DatagramPacket(datagram, datagram.size, address, targetPort))
        } catch (_: Exception) {
        }
    }

    fun close() {
        running = false
        try {
            socket.close()
        } catch (_: Exception) {
        }
        thread?.join(500)
        thread = null
    }
}