# Build an Android App for the ON (Over-Network) Protocol

## Overview

You are building an Android app that sends and receives real-time HEVC video and Opus audio over the ON (Over-Network) protocol. The ON protocol is a low-latency UDP-based transport with a specific binary wire format. The Android app must be byte-compatible with the desktop tools (`on_hevc_sender` / `on_hevc_receiver`) in the ON repository.

The desktop tools and the Android app exchange the **same ON v1 datagrams** over UDP. No translation layer is needed.

---

## 1. Prerequisites

| Component | Requirement |
|-----------|-------------|
| Android Studio | Hedgehog (2023.1.1) or newer |
| SDK Platform | API 34 (Android 14) |
| Build-Tools | 34.0.0 |
| NDK | r26 (26.1.10909125) |
| CMake | 3.22+ |
| JDK | 17 |
| Min device | Android 10 (API 29) |
| HEVC | Device SoC must support HEVC encode/decode (MediaCodec) |

---

## 2. Project Structure

Create an Android project with this structure:

```
android/
├── app/
│   ├── build.gradle.kts
│   └── src/main/
│       ├── AndroidManifest.xml
│       ├── java/com/on/mobile/
│       │   ├── OnProtocol.kt       # Wire format constants & builders
│       │   ├── OnTransport.kt      # UDP sender + receiver
│       │   ├── HevcEncoder.kt      # MediaCodec HEVC encoder
│       │   ├── HevcDecoder.kt      # MediaCodec HEVC decoder
│       │   ├── OpusCodec.kt        # libopus JNI (audio)
│       │   ├── AudioCapture.kt     # AudioPlaybackCapture
│       │   ├── AudioPlayback.kt    # AudioTrack output
│       │   ├── SenderEngine.kt     # Orchestrates capture→encode→send
│       │   ├── ReceiverEngine.kt   # Orchestrates receive→decode→render
│       │   └── MainActivity.kt     # Compose UI
│       └── jniLibs/                # libonopus.so (arm64, armeabi-v7a, x86_64)
└── README.md
```

---

## 3. ON Wire Format (must match desktop exactly)

### ON Header (18 bytes, big-endian)

| Offset | Size | Field |
|--------|------|-------|
| 0 | 1 | Version (=1) |
| 1 | 2 | Type (0x0001 DATA, 0x0007 HEARTBEAT, 0x0004 SESSION_INIT, 0x0005 SESSION_ACCEPT, 0x0006 SESSION_TERMINATE) |
| 3 | 2 | Stream ID (1 = video, 2 = audio) |
| 5 | 3 | Frame ID (24-bit) |
| 8 | 4 | Seq Num |
| 12 | 4 | Timestamp (ms) |
| 16 | 2 | Payload Length |

### Fragment Header (10 bytes, inside DATA payload)

| Offset | Size | Field |
|--------|------|-------|
| 0 | 2 | Fragment index |
| 2 | 2 | Fragment count |
| 4 | 4 | Frame size (total bytes) |
| 8 | 1 | Flags (bit 0 = keyframe) |
| 9 | 1 | Reserved |

### Limits
- Max payload per datagram: **1190 bytes** → **1180 bytes** of encoded data per chunk
- Max frame size: 32 MB (guard)
- Heartbeat interval: 500 ms both directions
- SESSION_INIT repeated once per second
- Frame reassembly timeout: 100 ms (incomplete → drop)

---

## 4. OnProtocol.kt — Wire format constants & builders

```kotlin
package com.on.mobile

import java.nio.ByteBuffer
import java.nio.ByteOrder

object OnProtocol {
    const val VERSION = 1
    const val HEADER_SIZE = 18
    const val FRAGMENT_HEADER_SIZE = 10
    const val MAX_PAYLOAD = 1190
    const val MAX_CHUNK = MAX_PAYLOAD - FRAGMENT_HEADER_SIZE // 1180
    const val TYPE_DATA = 0x0001
    const val TYPE_NACK = 0x0002
    const val TYPE_FEC = 0x0003
    const val TYPE_SESSION_INIT = 0x0004
    const val TYPE_SESSION_ACCEPT = 0x0005
    const val TYPE_SESSION_TERMINATE = 0x0006
    const val TYPE_HEARTBEAT = 0x0007
    const val TYPE_STATS = 0x0008
    const val FLAG_KEYFRAME = 0x01
    const val HEARTBEAT_REQUEST = 0
    const val HEARTBEAT_REPLY = 1
    const val STREAM_VIDEO = 1
    const val STREAM_AUDIO = 2
    const val FRAME_ID_MASK = 0xFFFFFF
    const val MAX_FRAME_SIZE = 32 * 1024 * 1024
    const val DEFAULT_PORT = 5000

    data class Header(val type: Int, val streamId: Int, val frameId: Int,
        val seqNum: Long, val timestampMs: Long, val payloadLength: Int)
    data class FragmentHeader(val index: Int, val count: Int, val frameSize: Int, val flags: Int)
    data class SessionInfo(val width: Int, val height: Int, val fps: Int,
        val audioSampleRate: Int, val audioChannels: Int)

    fun buildHeader(type: Int, streamId: Int, frameId: Int, seqNum: Long,
        timestampMs: Long, payloadLength: Int): ByteArray {
        val buffer = ByteBuffer.allocate(HEADER_SIZE).order(ByteOrder.BIG_ENDIAN)
        buffer.put(VERSION.toByte())
        buffer.putShort(type.toShort())
        buffer.putShort(streamId.toShort())
        buffer.put(((frameId shr 16) and 0xFF).toByte())
        buffer.put(((frameId shr 8) and 0xFF).toByte())
        buffer.put((frameId and 0xFF).toByte())
        buffer.putInt(seqNum.toInt())
        buffer.putInt(timestampMs.toInt())
        buffer.putShort(payloadLength.toShort())
        return buffer.array()
    }

    fun parseHeader(data: ByteArray, offset: Int = 0, length: Int = data.size - offset): Header? {
        if (length < HEADER_SIZE) return null
        if ((data[offset].toInt() and 0xFF) != VERSION) return null
        val buffer = ByteBuffer.wrap(data, offset, length).order(ByteOrder.BIG_ENDIAN)
        buffer.position(offset + 1)
        val type = buffer.short.toInt() and 0xFFFF
        val streamId = buffer.short.toInt() and 0xFFFF
        val b5 = data[offset + 5].toInt() and 0xFF
        val b6 = data[offset + 6].toInt() and 0xFF
        val b7 = data[offset + 7].toInt() and 0xFF
        val frameId = (b5 shl 16) or (b6 shl 8) or b7
        buffer.position(offset + 8)
        val seq = buffer.int.toLong() and 0xFFFFFFFFL
        val timestamp = buffer.int.toLong() and 0xFFFFFFFFL
        val payloadLength = buffer.short.toInt() and 0xFFFF
        if (HEADER_SIZE + payloadLength > length) return null
        return Header(type, streamId, frameId, seq, timestamp, payloadLength)
    }

    fun buildFragmentHeader(index: Int, count: Int, frameSize: Int, flags: Int): ByteArray {
        val buffer = ByteBuffer.allocate(FRAGMENT_HEADER_SIZE).order(ByteOrder.BIG_ENDIAN)
        buffer.putShort(index.toShort())
        buffer.putShort(count.toShort())
        buffer.putInt(frameSize)
        buffer.put(flags.toByte())
        buffer.put(0)
        return buffer.array()
    }

    fun parseFragmentHeader(data: ByteArray, offset: Int): FragmentHeader {
        val buffer = ByteBuffer.wrap(data, offset, FRAGMENT_HEADER_SIZE).order(ByteOrder.BIG_ENDIAN)
        val index = buffer.short.toInt() and 0xFFFF
        val count = buffer.short.toInt() and 0xFFFF
        val frameSize = buffer.int
        val flags = data[offset + 8].toInt() and 0xFF
        return FragmentHeader(index, count, frameSize, flags)
    }

    fun buildSessionInfo(info: SessionInfo): ByteArray {
        val buffer = ByteBuffer.allocate(14).order(ByteOrder.BIG_ENDIAN)
        buffer.put('O'.code.toByte()); buffer.put('N'.code.toByte())
        buffer.put('M'.code.toByte()); buffer.put('1'.code.toByte())
        buffer.putShort(info.width.toShort())
        buffer.putShort(info.height.toShort())
        buffer.putShort(info.fps.toShort())
        buffer.putShort(info.audioSampleRate.toShort())
        buffer.putShort(info.audioChannels.toShort())
        return buffer.array()
    }

    fun parseSessionInfo(payload: ByteArray): SessionInfo? {
        if (payload.size < 14) return null
        if (payload[0] != 'O'.code.toByte() || payload[1] != 'N'.code.toByte() ||
            payload[2] != 'M'.code.toByte() || payload[3] != '1'.code.toByte()) return null
        val buffer = ByteBuffer.wrap(payload).order(ByteOrder.BIG_ENDIAN)
        buffer.position(4)
        val width = buffer.short.toInt() and 0xFFFF
        val height = buffer.short.toInt() and 0xFFFF
        val fps = buffer.short.toInt() and 0xFFFF
        val rate = buffer.short.toInt() and 0xFFFF
        val channels = buffer.short.toInt() and 0xFFFF
        if (width <= 0 || height <= 0) return null
        return SessionInfo(width, height, fps, rate, channels)
    }
}
```

## 5. OnTransport.kt — UDP sender and receiver (COMPLETE IMPLEMENTATION)

Copy this file verbatim to `android/app/src/main/java/com/on/mobile/OnTransport.kt`. This is the core protocol implementation.

```kotlin
package com.on.mobile

import android.os.SystemClock
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.SocketException
import java.net.SocketTimeoutException
import java.util.concurrent.ConcurrentHashMap
import kotlin.math.max

data class OnLinkStats(
    val fps: Double = 0.0,
    val megabits: Double = 0.0,
    val rttMs: Double = 0.0,
    val lossPercent: Double = 0.0,
    val incompleteFrames: Long = 0,
    val frames: Long = 0
)

/**
 * ON sender: fragments HEVC access units and Opus packets into ON v1 DATA
 * datagrams, and keeps the session alive with heartbeats + SESSION_INIT.
 */
class OnSender(
    host: String,
    private val port: Int,
    private val sessionInfo: () -> OnProtocol.SessionInfo
) {
    private val remote = InetSocketAddress(InetAddress.getByName(host), port)
    private val socket = DatagramSocket()
    private val sendLock = Any()

    private val mirror: InetSocketAddress? =
        if (isBroadcastAddress(host)) {
            InetSocketAddress(InetAddress.getByName(LOOPBACK), port)
        } else {
            null
        }

    init {
        if (mirror != null) socket.broadcast = true
    }

    val isBroadcast: Boolean get() = mirror != null

    @Volatile private var running = false
    private var controlThread: Thread? = null

    private var seq = 0L
    private var audioSeq = 0L
    private var videoFrameId = 0
    private var audioFrameId = 0
    private var pingSeq = 0L
    private val pendingPings = HashMap<Long, Long>()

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
        lastStatsMs = SystemClock.elapsedRealtime()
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
                transmit(datagram, OnProtocol.HEADER_SIZE + payloadSize)
                fragmentsSent++
                bytesSent += chunk.toLong()
            } catch (_: Exception) {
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
            SystemClock.elapsedRealtime(),
            payload.size
        )
        val datagram = ByteArray(OnProtocol.HEADER_SIZE + payload.size)
        System.arraycopy(header, 0, datagram, 0, OnProtocol.HEADER_SIZE)
        System.arraycopy(payload, 0, datagram, OnProtocol.HEADER_SIZE, payload.size)
        sendRaw(datagram)
    }

    private fun sendRaw(datagram: ByteArray) {
        try {
            transmit(datagram, datagram.size)
        } catch (_: Exception) {
        }
    }

    private fun transmit(datagram: ByteArray, length: Int) {
        synchronized(sendLock) {
            socket.send(DatagramPacket(datagram, length, remote))
            mirror?.let { target -> socket.send(DatagramPacket(datagram, length, target)) }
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
                            rttMs = (SystemClock.elapsedRealtime() - sentAt).toDouble()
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
                                    DatagramPacket(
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

            val now = SystemClock.elapsedRealtime()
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

    fun stats(): OnLinkStats {
        val now = SystemClock.elapsedRealtime()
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

    companion object {
        const val BROADCAST = "255.255.255.255"
        private const val LOOPBACK = "127.0.0.1"

        fun isBroadcastAddress(host: String): Boolean {
            val parts = host.split(".")
            if (parts.size != 4) return false
            val octets = parts.map { part -> part.toIntOrNull() ?: return false }
            if (octets.any { it !in 0..255 }) return false
            return octets.all { it == 255 } || octets[3] == 255
        }
    }
}

/**
 * ON receiver: reassembles fragmented access units, answers heartbeats and
 * reports loss/bitrate/RTT statistics.
 */
class OnReceiver(
    private val port: Int,
    private val onVideo: (ByteArray) -> Unit,
    private val onAudio: (ByteArray) -> Unit,
    private val onSession: (OnProtocol.SessionInfo) -> Unit,
    private val onStats: (OnLinkStats) -> Unit
) {
    private val socket = DatagramSocket(null)

    @Volatile private var running = false
    private var thread: Thread? = null

    private val pending = LinkedHashMap<Long, Assembly>()
    private val assembliesLock = Any()

    @Volatile private var needKeyframe = true
    private var peer: InetSocketAddress? = null

    private var pingSeq = 0L
    private val pendingPings = HashMap<Long, Long>()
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
            socket.bind(InetSocketAddress(port))
            socket.soTimeout = 20
        } catch (error: Exception) {
            throw IllegalStateException("No se pudo abrir UDP $port: ${error.message}", error)
        }
        running = true
        lastStatsMs = SystemClock.elapsedRealtime()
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
            peer = InetSocketAddress(packet.address, packet.port)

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

        val now = SystemClock.elapsedRealtime()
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
                rttMs = (SystemClock.elapsedRealtime() - sentAt).toDouble()
            }
        }
    }

    private fun sweep() {
        val now = SystemClock.elapsedRealtime()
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
        val now = SystemClock.elapsedRealtime()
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

    private fun sendTo(address: InetAddress, targetPort: Int, datagram: ByteArray) {
        try {
            socket.send(DatagramPacket(datagram, datagram.size, address, targetPort))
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

```

---

## 5b. OnTransport Key Behaviors Summary

### OnSender
- Fragments frames into 1180-byte chunks
- Separate seq counters for video (seq) and audio (audioSeq)
- Sends SESSION_INIT every 1s with SessionInfo (width, height, fps, audio rate, channels)
- Sends heartbeats every 500ms, tracks RTT via pendingPings map
- When broadcasting, mirrors each datagram to 127.0.0.1
- set socket.broadcast = true for broadcast addresses
- Video stream id = 1, audio stream id = 2
- Frame IDs are 24-bit, increment per frame
- Prepend VPS/SPS/PPS to every keyframe so receivers can join at any IDR

### OnReceiver
- Binds to UDP port with reuseAddress = true
- Reassembles fragments: key = (streamId << 32) | frameId
- Drops incomplete frames after 100ms timeout
- needKeyframe flag: waits for first keyframe before decoding video
- Answers heartbeat requests with replies
- Sends own heartbeats every 1s to peer
- Reports stats: FPS, Mbps, RTT, loss %, incomplete frames, total frames
- Loss % calculated over 1-second windows of fragment counts

---

## 6. MediaCodec HEVC Encoder

```kotlin
val format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_HEVC, width, height)
format.setInteger(MediaFormat.KEY_FRAME_RATE, fps)
format.setInteger(MediaFormat.KEY_BIT_RATE, bitrate)
format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
val encoder = MediaCodec.createEncoderByType(MediaFormat.MIMETYPE_VIDEO_HEVC)
encoder.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
encoder.start()
```

- Input: Surface (from VirtualDisplay / MediaProjection)
- Output: ByteBuffer with HEVC access units
- Check MediaCodecList for HEVC support before encoding; report clear error if missing
- Prepend VPS/SPS/PPS (extracted from first keyframe) to every subsequent keyframe

## 7. MediaCodec HEVC Decoder

```kotlin
val decoder = MediaCodec.createDecoderByType(MediaFormat.MIMETYPE_VIDEO_HEVC)
val format = MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_HEVC, width, height)
decoder.configure(format, surface, null, 0)
decoder.start()
```

- Input: HEVC access units from OnReceiver.onVideo callback
- Output: Surface (SurfaceView or TextureView)
- Wait for keyframe before starting decode (needKeyframe pattern)

## 8. Opus Audio (libopus via JNI)

- Encode: PCM 16-bit → Opus (48 kHz, stereo, 20ms frames, 128 kbps)
- Decode: Opus → PCM 16-bit for AudioTrack
- Build libopus.so for arm64-v8a, armeabi-v7a, x86_64 via NDK CMake
- JNI entry points must be exported (verify with nm -D)
- Audio packets marked as keyframes (every Opus packet independently decodable)

## 9. Audio Capture & Playback

### Capture (sender)
- Use AudioPlaybackCapture (Android 10+) to capture system audio
- Falls back to video-only if capture not permitted (DRM content)
- Feed captured PCM to Opus encoder

### Playback (receiver)
- Use AudioTrack at 48 kHz, stereo, 16-bit PCM
- Decode Opus packets and write to AudioTrack

## 10. SenderEngine & ReceiverEngine

### SenderEngine
Orchestrates:
1. MediaProjection consent → VirtualDisplay → MediaCodec encoder
2. AudioPlaybackCapture → Opus encoder (optional)
3. OnSender.sendVideo() / sendAudio() for each encoded frame
4. Manage lifecycle (start/stop)

### ReceiverEngine
Orchestrates:
1. OnReceiver.start() on UDP port
2. onVideo callback → HevcDecoder → Surface
3. onAudio callback → OpusCodec.decode() → AudioTrack
4. onSession callback → configure decoder dimensions
5. onStats callback → update UI

## 11. MainActivity (Compose UI)

Simple Compose UI with:
- Mode toggle: Sender / Receiver
- Sender: host IP input, port input, start/stop button, stats display (FPS, Mbps, RTT)
- Receiver: port input, start/stop button, video SurfaceView, stats display
- Stats: FPS, bitrate (Mbps), RTT (ms), packet loss (%), frames count

## 12. AndroidManifest.xml Permissions

```xml
<uses-permission android:name="android.permission.INTERNET" />
<uses-permission android:name="android.permission.RECORD_AUDIO" />
<uses-permission android:name="android.permission.FOREGROUND_SERVICE" />
<uses-permission android:name="android.permission.FOREGROUND_SERVICE_MEDIA_PROJECTION" />
```

MediaProjection requires a runtime consent dialog (user must approve screen capture).

## 13. Build & Run

```bash
cd android
./gradlew assembleDebug
# APK: app/build/outputs/apk/debug/app-debug.apk
```

Run unit tests (validate wire format):
```bash
./gradlew testDebugUnitTest
```

Deploy to device:
```bash
adb install app/build/outputs/apk/debug/app-debug.apk
```

## 14. Interoperability with Desktop

| Desktop command | Android equivalent |
|-----------------|-------------------|
| `on_hevc_receiver --port 5000` | Android receiver on port 5000 |
| `on_hevc_sender --remote <ip> --port 5000` | Android sender to that IP |
| `on_hevc_sender --port 5000` (broadcast) | Android sender to 255.255.255.255 |

Notes:
- Desktop receiver ignores stream id 2 by default; pass `--stream-id 0` to accept any stream
- Audio uses stream id 2; video uses stream id 1
- Audio packets marked as keyframes (every Opus packet independently decodable)
- SESSION_INIT (type 0x0004) carries width/height/fps/audio format
- Desktop sender prepends VPS/SPS/PPS to keyframes — Android must do the same

## 15. Common Pitfalls

1. HEVC availability varies by SoC — check MediaCodecList before encoding
2. AudioPlaybackCapture only captures apps that permit capture — DRM content stays silent
3. Broadcast needs socket.broadcast = true on Android
4. Loopback mirroring — when broadcasting, also send to 127.0.0.1
5. Keyframe requirement — receiver waits for keyframe before decoding
6. Frame reassembly timeout — incomplete frames dropped after 100ms
7. Separate seq counters — video and audio must use independent sequence numbers
8. VPS/SPS/PPS must be prepended to every keyframe for receiver join-at-any-IDR

## 16. Verification Checklist

- [ ] `./gradlew testDebugUnitTest` passes (wire format tests)
- [ ] `./gradlew assembleDebug` produces APK
- [ ] APK installs on Android 10+ device
- [ ] Sender mode: captures screen, encodes HEVC, sends UDP
- [ ] Receiver mode: receives UDP, decodes HEVC, displays video
- [ ] Android sender → desktop receiver works (same port)
- [ ] Desktop sender → Android receiver works (same port)
- [ ] Stats display: FPS, Mbps, RTT, loss %
- [ ] Audio capture and playback works (if supported by device)

## 17. Protocol Reality Check

*Important context for an AI (or human) using this document to build the app. This section documents the current state of the ON protocol implementation and known limitations.*

### Current Implementation State
- The ON protocol in this repository is effectively a **renamed OMT protocol** - the service type `_on._tcp`, subscription tag `<ONSubscribe>`, and library `on_app` were changed through renaming, but there is **no independent ON protocol specification** in the repository.
- The protocol currently only works **ON↔ON** (between two instances of this implementation). There is **no desktop app, SDK, or external device** that implements the ON protocol for cross-platform interoperability.
- The desktop receiver that exists (`on_hevc_receiver`) is part of the OMT/ON repository but the protocol specification document does not exist independently.

### What the Protocol Supports (verified working)
- UDP datagrams with ON v1 wire format (18-byte header + 10-byte fragment header, big-endian)
- HEVC video (Annex-B) over stream ID 1
- Opus audio over stream ID 2
- SESSION_INIT (type 0x0004) with width/height/fps/audio format
- Heartbeats (type 0x0007) every 500ms request / 1s sent
- Fragmentation into 1180-byte chunks with keyframe flags
- VPS/SPS/PPS prepended to every keyframe for join-at-any-IDR
- Stats: FPS, bitrate (Mbps), RTT (ms), packet loss (%), frame counts
- MediaProjection + VirtualDisplay for screen capture on Android 10+
- AudioPlaybackCapture fallback (DRM content stays silent)

### Known Limitations / Missing for "True" Protocol ON
1. **No protocol specification document** - wire format is implemented but not documented externally; any client must reverse-engineer from the code
2. **No external counterpart** - only ON↔ON works; no ON↔OMT, ON↔any-other-device is possible without the spec
3. **Identifiers not frozen** - `_on._tcp`, `<ONSubscribe>`, and `on_app` library were renamed but not versioned/stabilized; a client built from this doc may be incompatible with future changes
4. **No TLS/authentication** - anyone on LAN who opens ports 6400-6410 and sends the XML `<ONSubscribe .../>` subscribes; no encryption or PIN
5. **IPv4 only** - bridge creates socket with `AF_INET` + `INADDR_ANY`; no `SO_REUSEADDR` per interface nor selection on Wi-Fi+Ethernet+USB multihome
6. **Fixed ports 6400-6410** - no port negotiation or announcement beyond DNS-SD registration; against another implementation, port must be confirmed
7. **No metadata beyond 16B + BT.601/709 color space** - no HDR, alpha, subtitles, or keyers defined on the wire
8. **Session state not persistent** - network changes (Wi-Fi switch, interface down/up) may lose session; no session resumption across brief disconnections
9. **No long-duration testing** - no verified end-to-end reconnection, packet loss handling, or two-camera simultaneous streams
10. **ON not in CI/releases** - module has not been committed (22 Kotlin files, `cpp/`, `libs/`, `proguard-rules.pro`, resources); the app may not distribute reliably

### For an AI Building from This Document
- The AI will produce code that sends/receives ON v1 datagrams correctly *between two instances of this implementation*
- The AI should NOT expect to connect to desktop OMT, NDI, SRT, or any other protocol without the specification being written first
- If the goal is "connect to existing ON desktop app", the AI must understand today there is **no such app** - only `OnMonitor.kt` within this implementation
- If the goal is "build an ON-compatible app that works with a future spec", the AI should freeze the wire format constants and document assumptions
- Critical: the AI must prepend VPS/SPS/PPS to every keyframe (desktop does this, and the receiver `needKeyframe` flag expects it)
- Critical: use separate seq counters for video and audio (implemented in OnSender/OnReceiver)
- Critical: the receiver waits for first keyframe before decoding video (needKeyframe pattern)

### Recommended Next Steps (outside this document's scope)
1. Write the ON protocol specification (wire format version, codecs, handshake rules, error rules)
2. Freeze service type/tag/library identifiers and version them
3. Build a minimal desktop ON client to test interop
4. Decide if ON is compatible with OMT or a separate protocol
5. Add TLS/authentication if required
6. Test on actual Android device

## 17. HevcEncoder.kt — Complete HEVC Encoder (copy verbatim)

```kotlin
package com.on.mobile

import android.media.MediaCodec
import android.media.MediaCodecInfo
import android.media.MediaFormat
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.view.Surface

/**
 * HEVC encoder fed through an input Surface (MediaProjection VirtualDisplay).
 * Output access units are normalized to Annex-B and carry VPS/SPS/PPS in-band
 * on every keyframe, so a receiver can join at any keyframe.
 */
class HevcEncoder(
    private val profile: OnProfile,
    private val onAccessUnit: (data: ByteArray, keyframe: Boolean, ptsMs: Long) -> Unit,
    private val onError: (String) -> Unit
) {
    companion object {
        const val MIME = "video/hevc"
    }

    private var codec: MediaCodec? = null
    private var handlerThread: HandlerThread? = null
    private var inputSurface: Surface? = null
    private var parameterSets: ByteArray? = null
    @Volatile private var running = false

    val surface: Surface? get() = inputSurface

    fun start(): Boolean {
        val format = MediaFormat.createVideoFormat(MIME, profile.width, profile.height).apply {
            setInteger(
                MediaFormat.KEY_COLOR_FORMAT,
                MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface
            )
            setInteger(MediaFormat.KEY_BIT_RATE, profile.bitrate)
            setInteger(MediaFormat.KEY_FRAME_RATE, profile.fps)
            setInteger(MediaFormat.KEY_I_FRAME_INTERVAL, 1)
            try {
                setInteger(
                    MediaFormat.KEY_BITRATE_MODE,
                    MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR
                )
            } catch (_: Exception) {
            }
            try {
                setLong(MediaFormat.KEY_REPEAT_PREVIOUS_FRAME_AFTER, 100_000L)
            } catch (_: Exception) {
            }
            try {
                setInteger(MediaFormat.KEY_MAX_B_FRAMES, 0)
            } catch (_: Exception) {
            }
            try {
                setInteger(MediaFormat.KEY_PRIORITY, 0)
            } catch (_: Exception) {
            }
        }

        return try {
            val thread = HandlerThread("on-hevc-encoder").also { it.start() }
            handlerThread = thread
            val handler = Handler(thread.looper)
            val encoder = MediaCodec.createEncoderByType(MIME)
            encoder.setCallback(object : MediaCodec.Callback() {
                override fun onInputBufferAvailable(codec: MediaCodec, index: Int) {
                }

                override fun onOutputBufferAvailable(
                    codec: MediaCodec,
                    index: Int,
                    info: MediaCodec.BufferInfo
                ) {
                    try {
                        val buffer = codec.getOutputBuffer(index)
                        if (buffer != null && info.size > 0) {
                            val data = ByteArray(info.size)
                            buffer.position(info.offset)
                            buffer.get(data)

                            if ((info.flags and MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0) {
                                parameterSets = NalUnits.toAnnexB(data)
                            } else {
                                val keyframe =
                                    (info.flags and MediaCodec.BUFFER_FLAG_KEY_FRAME) != 0
                                var accessUnit = NalUnits.toAnnexB(data)
                                if (keyframe) {
                                    parameterSets?.let { accessUnit = it + accessUnit }
                                }
                                if (accessUnit.isNotEmpty()) {
                                    onAccessUnit(accessUnit, keyframe, info.presentationTimeUs / 1000)
                                }
                            }
                        }
                    } catch (error: Exception) {
                        onError("Salida del encoder HEVC: ${error.message}")
                    } finally {
                        try {
                            codec.releaseOutputBuffer(index, false)
                        } catch (_: Exception) {
                        }
                    }
                }

                override fun onOutputFormatChanged(codec: MediaCodec, format: MediaFormat) {
                    try {
                        val csd = format.getByteBuffer("csd-0")
                        if (csd != null) {
                            val bytes = ByteArray(csd.remaining())
                            csd.get(bytes)
                            parameterSets = NalUnits.toAnnexB(bytes)
                        }
                    } catch (_: Exception) {
                    }
                }

                override fun onError(codec: MediaCodec, error: MediaCodec.CodecException) {
                    onError("Encoder HEVC: ${error.diagnosticInfo ?: error.message}")
                }
            }, handler)

            encoder.configure(format, null, null, MediaCodec.CONFIGURE_FLAG_ENCODE)
            inputSurface = encoder.createInputSurface()
            encoder.start()
            codec = encoder
            running = true
            true
        } catch (error: Exception) {
            onError("No se pudo crear el encoder HEVC: ${error.message}")
            release()
            false
        }
    }

    fun requestKeyFrame() {
        val encoder = codec ?: return
        try {
            val params = Bundle()
            params.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME, 0)
            encoder.setParameters(params)
        } catch (_: Exception) {
        }
    }

    fun release() {
        running = false
        try {
            codec?.stop()
        } catch (_: Exception) {
        }
        try {
            codec?.release()
        } catch (_: Exception) {
        }
        codec = null
        try {
            inputSurface?.release()
        } catch (_: Exception) {
        }
        inputSurface = null
        handlerThread?.quitSafely()
        handlerThread = null
        parameterSets = null
    }

    val isRunning: Boolean get() = running
}

```

---

## 18. HevcDecoder.kt — Complete HEVC Decoder (copy verbatim)

```kotlin
package com.on.mobile

import android.media.MediaCodec
import android.media.MediaFormat
import android.os.Handler
import android.os.HandlerThread
import android.os.SystemClock
import android.view.Surface
import java.nio.ByteBuffer

/**
 * HEVC decoder that consumes Annex-B access units reassembled from ON.
 * The parameter sets are taken from the first keyframe (the sender repeats
 * VPS/SPS/PPS on every IDR), which lets the decoder start at any join point.
 */
class HevcDecoder(
    private val surface: Surface,
    private val onError: (String) -> Unit,
    private val onFrameDecoded: (Long) -> Unit
) {
    companion object {
        const val MIME = "video/hevc"
    }

    private val lock = Any()
    private val queue = ArrayDeque<Pair<ByteArray, Long>>()
    private val availableInputs = ArrayDeque<Int>()

    private var codec: MediaCodec? = null
    private var handlerThread: HandlerThread? = null
    @Volatile private var configured = false
    @Volatile private var failed = false
    @Volatile private var running = false

    private var videoWidth = 1920
    private var videoHeight = 1080

    fun setVideoSize(width: Int, height: Int) {
        if (width > 0 && height > 0) {
            videoWidth = width
            videoHeight = height
        }
    }

    /** Called from the ON receive thread. */
    fun submit(accessUnit: ByteArray) {
        if (accessUnit.isEmpty() || failed) return
        if (!configured && !configure(accessUnit)) return
        synchronized(lock) {
            if (queue.size >= 12) queue.removeFirst()
            queue.addLast(accessUnit to SystemClock.elapsedRealtime())
        }
        pump()
    }

    private fun configure(accessUnit: ByteArray): Boolean {
        val parameterSets = NalUnits.parameterSets(accessUnit)
        if (parameterSets == null) return false

        return try {
            val thread = HandlerThread("on-hevc-decoder").also { it.start() }
            handlerThread = thread
            val handler = Handler(thread.looper)
            val decoder = MediaCodec.createDecoderByType(MIME)
            decoder.setCallback(object : MediaCodec.Callback() {
                override fun onInputBufferAvailable(codec: MediaCodec, index: Int) {
                    synchronized(lock) { availableInputs.addLast(index) }
                    pump()
                }

                override fun onOutputBufferAvailable(
                    codec: MediaCodec,
                    index: Int,
                    info: MediaCodec.BufferInfo
                ) {
                    try {
                        codec.releaseOutputBuffer(index, true)
                        if (info.size > 0) onFrameDecoded(info.presentationTimeUs / 1000)
                    } catch (_: Exception) {
                    }
                }

                override fun onOutputFormatChanged(codec: MediaCodec, format: MediaFormat) {
                    val width = format.getInteger(MediaFormat.KEY_WIDTH, videoWidth)
                    val height = format.getInteger(MediaFormat.KEY_HEIGHT, videoHeight)
                    if (width > 0 && height > 0) {
                        videoWidth = width
                        videoHeight = height
                    }
                }

                override fun onError(codec: MediaCodec, error: MediaCodec.CodecException) {
                    onError("Decoder HEVC: ${error.diagnosticInfo ?: error.message}")
                }
            }, handler)

            val format = MediaFormat.createVideoFormat(MIME, videoWidth, videoHeight).apply {
                setByteBuffer("csd-0", ByteBuffer.wrap(parameterSets))
            }
            decoder.configure(format, surface, null, 0)
            decoder.start()
            codec = decoder
            configured = true
            running = true
            true
        } catch (error: Exception) {
            failed = true
            onError("No se pudo iniciar el decoder HEVC: ${error.message}")
            false
        }
    }

    private fun pump() {
        val decoder = codec ?: return
        while (true) {
            val next = synchronized(lock) {
                if (queue.isEmpty() || availableInputs.isEmpty()) {
                    null
                } else {
                    availableInputs.removeFirst() to queue.removeFirst()
                }
            } ?: return

            val index = next.first
            val frame = next.second.first
            val ptsMs = next.second.second

            try {
                val buffer = decoder.getInputBuffer(index)
                if (buffer == null || frame.size > buffer.capacity()) {
                    decoder.queueInputBuffer(index, 0, 0, ptsMs * 1000, 0)
                    continue
                }
                buffer.clear()
                buffer.put(frame)
                decoder.queueInputBuffer(index, 0, frame.size, ptsMs * 1000, 0)
            } catch (_: Exception) {
            }
        }
    }

    fun release() {
        running = false
        configured = false
        try {
            codec?.stop()
        } catch (_: Exception) {
        }
        try {
            codec?.release()
        } catch (_: Exception) {
        }
        codec = null
        handlerThread?.quitSafely()
        handlerThread = null
        synchronized(lock) {
            queue.clear()
            availableInputs.clear()
        }
    }

    val isRunning: Boolean get() = running
}

```

---

## 19. NalUnits.kt — Annex-B HEVC helpers (copy verbatim)

```kotlin
package com.on.mobile

import java.io.ByteArrayOutputStream

/** Annex-B helpers for HEVC (H.265) access units coming out of MediaCodec. */
object NalUnits {

    private val START_CODE = byteArrayOf(0, 0, 0, 1)

    fun typeOf(nal: ByteArray): Int {
        if (nal.isEmpty()) return -1
        return (nal[0].toInt() shr 1) and 0x3F
    }

    fun isParameterSet(nal: ByteArray): Boolean {
        val type = typeOf(nal)
        return type == 32 || type == 33 || type == 34 // VPS / SPS / PPS
    }

    fun isKeyframe(accessUnit: ByteArray): Boolean {
        for (nal in split(accessUnit)) {
            val type = typeOf(nal)
            if (type in 16..23) return true // BLA_W_LP .. CRA_NUT
        }
        return false
    }

    /** Splits an Annex-B byte stream into NAL units (without start codes). */
    fun split(data: ByteArray): List<ByteArray> {
        val units = ArrayList<ByteArray>(4)
        var i = 0
        var nalStart = -1
        while (i + 3 <= data.size) {
            val isFourByte = i + 4 <= data.size && data[i] == 0.toByte() &&
                data[i + 1] == 0.toByte() && data[i + 2] == 0.toByte() && data[i + 3] == 1.toByte()
            var startCodeLength = 0
            if (isFourByte) {
                startCodeLength = 4
            } else if (data[i] == 0.toByte() && data[i + 1] == 0.toByte() && data[i + 2] == 1.toByte()) {
                startCodeLength = 3
            }
            if (startCodeLength > 0) {
                if (nalStart >= 0 && i > nalStart) {
                    units.add(data.copyOfRange(nalStart, i))
                }
                nalStart = i + startCodeLength
                i += startCodeLength
            } else {
                i++
            }
        }
        if (nalStart >= 0 && nalStart < data.size) {
            units.add(data.copyOfRange(nalStart, data.size))
        }
        return units
    }

    /** Normalizes a MediaCodec buffer to Annex-B. */
    fun toAnnexB(data: ByteArray, offset: Int = 0, length: Int = data.size - offset): ByteArray {
        if (length <= 0) return ByteArray(0)
        val slice = data.copyOfRange(offset, offset + length)
        if (startsWithStartCode(slice)) return slice

        val out = ByteArrayOutputStream(slice.size + 16)
        var i = 0
        while (i + 4 <= slice.size) {
            val len = ((slice[i].toInt() and 0xFF) shl 24) or
                ((slice[i + 1].toInt() and 0xFF) shl 16) or
                ((slice[i + 2].toInt() and 0xFF) shl 8) or
                (slice[i + 3].toInt() and 0xFF)
            if (len <= 0 || i + 4 + len > slice.size) {
                return slice
            }
            out.write(START_CODE)
            out.write(slice, i + 4, len)
            i += 4 + len
        }
        if (i != slice.size) return slice
        return out.toByteArray()
    }

    fun parameterSets(data: ByteArray): ByteArray? {
        val out = ByteArrayOutputStream()
        for (nal in split(data)) {
            if (isParameterSet(nal)) {
                out.write(START_CODE)
                out.write(nal)
            }
        }
        return if (out.size() == 0) null else out.toByteArray()
    }

    fun extractParameterSets(data: ByteArray): ByteArray? = parameterSets(data)

    private fun startsWithStartCode(data: ByteArray): Boolean {
        if (data.size >= 4 && data[0] == 0.toByte() && data[1] == 0.toByte() &&
            data[2] == 0.toByte() && data[3] == 1.toByte()
        ) {
            return true
        }
        return data.size >= 3 && data[0] == 0.toByte() && data[1] == 0.toByte() &&
            data[2] == 1.toByte()
    }
}

```

---

## 20. OnProfile.kt — Video profile configuration

```kotlin
package com.on.mobile

/** Video profiles requested for ON Mobile (same targets as the desktop apps).
 * Bitrates now include headroom for Opus 48 kHz stereo audio (~128 kbps).
 */
enum class OnProfile(
    val label: String,
    val width: Int,
    val height: Int,
    val fps: Int,
    val bitrate: Int
) {
    P720_30("720p30 - 5 Mbps (with audio)", 1280, 720, 30, 5_000_000),
    P1080_30("1080p30 - 9 Mbps (with audio)", 1920, 1080, 30, 9_000_000),
    P1080_60("1080p60 - 13 Mbps (with audio)", 1920, 1080, 60, 13_000_000);

    override fun toString(): String = label

    companion object {
        fun fromIndex(index: Int): OnProfile = entries.getOrElse(index) { P1080_30 }
    }
}

/** Audio profile: Opus, 48 kHz, stereo, 20 ms frames. */
object OnAudioProfile {
    const val SAMPLE_RATE = 48_000
    const val CHANNELS = 2
    const val FRAME_SAMPLES = 960 // 20 ms
    const val BITRATE = 128_000
}

```

---

## 21. SenderEngine.kt — Sender orchestration (copy verbatim)

```kotlin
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

```

---

## 22. ReceiverEngine.kt — Receiver orchestration (copy verbatim)

```kotlin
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

```

---

## 23. OpusCodec.kt — JNI Opus wrapper (copy verbatim)

```kotlin
package com.on.mobile

/** JNI facade over the vendored libopus (see src/main/cpp/opus_jni.cpp). */
object OpusCodec {

    init {
        System.loadLibrary("onopus")
    }

    external fun nativeVersion(): String

    external fun nativeCreateEncoder(sampleRate: Int, channels: Int, bitrate: Int): Long

    external fun nativeCreateDecoder(sampleRate: Int, channels: Int): Long

    external fun nativeEncode(handle: Long, pcm: ShortArray, frameSize: Int): ByteArray?

    external fun nativeDecode(handle: Long, packet: ByteArray, outPcm: ShortArray): Int

    external fun nativeDestroyEncoder(handle: Long)

    external fun nativeDestroyDecoder(handle: Long)

    fun newEncoder(): Long = nativeCreateEncoder(
        OnAudioProfile.SAMPLE_RATE,
        OnAudioProfile.CHANNELS,
        OnAudioProfile.BITRATE
    )

    fun newDecoder(): Long = nativeCreateDecoder(
        OnAudioProfile.SAMPLE_RATE,
        OnAudioProfile.CHANNELS
    )
}

```

---

## 24. AudioCapture.kt — System audio capture (copy verbatim)

```kotlin
package com.on.mobile

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioPlaybackCaptureConfiguration
import android.media.AudioRecord
import android.media.projection.MediaProjection
import android.os.SystemClock
import kotlin.math.max

/**
 * Captures the device's playback audio (apps that allow capture) through
 * AudioPlaybackCapture and encodes it to 20 ms Opus packets at 48 kHz stereo.
 */
class AudioCapture(
    private val projection: MediaProjection,
    private val onPacket: (packet: ByteArray, ptsMs: Long) -> Unit,
    private val onError: (String) -> Unit
) {
    private var record: AudioRecord? = null
    private var thread: Thread? = null
    private var encoderHandle = 0L
    @Volatile private var running = false

    fun start(): Boolean {
        val configuration = try {
            AudioPlaybackCaptureConfiguration.Builder(projection)
                .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                .addMatchingUsage(AudioAttributes.USAGE_GAME)
                .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN)
                .build()
        } catch (error: Exception) {
            onError("AudioPlaybackCapture no disponible: ${error.message}")
            return false
        }

        val audioFormat = AudioFormat.Builder()
            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
            .setSampleRate(OnAudioProfile.SAMPLE_RATE)
            .setChannelMask(AudioFormat.CHANNEL_IN_STEREO)
            .build()

        val frameBytes = OnAudioProfile.FRAME_SAMPLES * OnAudioProfile.CHANNELS * 2
        val minBuffer = AudioRecord.getMinBufferSize(
            OnAudioProfile.SAMPLE_RATE,
            AudioFormat.CHANNEL_IN_STEREO,
            AudioFormat.ENCODING_PCM_16BIT
        )

        val audioRecord = try {
            AudioRecord.Builder()
                .setAudioFormat(audioFormat)
                .setBufferSizeInBytes(max(minBuffer, frameBytes * 8))
                .setAudioPlaybackCaptureConfig(configuration)
                .build()
        } catch (error: Exception) {
            onError("No se pudo crear AudioRecord: ${error.message}")
            return false
        }

        if (audioRecord.state != AudioRecord.STATE_INITIALIZED) {
            onError("AudioRecord no inicializado (¿permiso RECORD_AUDIO?)")
            audioRecord.release()
            return false
        }

        encoderHandle = OpusCodec.newEncoder()
        if (encoderHandle == 0L) {
            onError("No se pudo crear el encoder Opus")
            audioRecord.release()
            return false
        }

        record = audioRecord
        audioRecord.startRecording()
        running = true

        thread = Thread({ captureLoop(audioRecord) }, "on-audio-capture").also {
            it.isDaemon = true
            it.start()
        }
        return true
    }

    private fun captureLoop(audioRecord: AudioRecord) {
        val frame = ShortArray(OnAudioProfile.FRAME_SAMPLES * OnAudioProfile.CHANNELS)
        var filled = 0
        while (running) {
            val read = try {
                audioRecord.read(frame, filled, frame.size - filled)
            } catch (_: Exception) {
                -1
            }
            if (read < 0) break
            if (read == 0) continue
            filled += read
            if (filled < frame.size) continue

            val packet = OpusCodec.nativeEncode(encoderHandle, frame, OnAudioProfile.FRAME_SAMPLES)
            if (packet != null) {
                onPacket(packet, SystemClock.elapsedRealtime())
            }
            filled = 0
        }
    }

    fun stop() {
        running = false
        try {
            record?.stop()
        } catch (_: Exception) {
        }
        try {
            record?.release()
        } catch (_: Exception) {
        }
        record = null
        thread?.join(500)
        thread = null
        if (encoderHandle != 0L) {
            OpusCodec.nativeDestroyEncoder(encoderHandle)
            encoderHandle = 0L
        }
    }
}

```

---

## 25. AudioPlayback.kt — Audio playback (copy verbatim)

```kotlin
package com.on.mobile

import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import kotlin.math.max

/** Decodes Opus packets with libopus and plays them through AudioTrack. */
class AudioPlayback(private val onError: (String) -> Unit) {

    private val queue = LinkedBlockingQueue<ByteArray>(60)
    private var track: AudioTrack? = null
    private var decoderHandle = 0L
    private var thread: Thread? = null
    @Volatile private var running = false

    fun start(): Boolean {
        val frameBytes = OnAudioProfile.FRAME_SAMPLES * OnAudioProfile.CHANNELS * 2
        val minBuffer = AudioTrack.getMinBufferSize(
            OnAudioProfile.SAMPLE_RATE,
            AudioFormat.CHANNEL_OUT_STEREO,
            AudioFormat.ENCODING_PCM_16BIT
        )

        val audioTrack = try {
            AudioTrack.Builder()
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MOVIE)
                        .build()
                )
                .setAudioFormat(
                    AudioFormat.Builder()
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .setSampleRate(OnAudioProfile.SAMPLE_RATE)
                        .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                        .build()
                )
                .setBufferSizeInBytes(max(minBuffer, frameBytes * 8))
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build()
        } catch (error: Exception) {
            onError("No se pudo crear AudioTrack: ${error.message}")
            return false
        }

        if (audioTrack.state != AudioTrack.STATE_INITIALIZED) {
            onError("AudioTrack no inicializado")
            audioTrack.release()
            return false
        }

        decoderHandle = OpusCodec.newDecoder()
        if (decoderHandle == 0L) {
            onError("No se pudo crear el decoder Opus")
            audioTrack.release()
            return false
        }

        track = audioTrack
        audioTrack.play()
        running = true
        thread = Thread({ playbackLoop(audioTrack) }, "on-audio-playback").also {
            it.isDaemon = true
            it.start()
        }
        return true
    }

    /** Called from the ON receive thread; never blocks. */
    fun submit(packet: ByteArray) {
        if (!running) return
        if (!queue.offer(packet)) {
            queue.poll()
            queue.offer(packet)
        }
    }

    private fun playbackLoop(audioTrack: AudioTrack) {
        val pcm = ShortArray(OnAudioProfile.FRAME_SAMPLES * OnAudioProfile.CHANNELS)
        while (running) {
            val packet = try {
                queue.poll(200, TimeUnit.MILLISECONDS)
            } catch (_: InterruptedException) {
                break
            } ?: continue

            val decoded = OpusCodec.nativeDecode(decoderHandle, packet, pcm)
            if (decoded <= 0) continue
            val samples = decoded * OnAudioProfile.CHANNELS
            try {
                audioTrack.write(pcm, 0, samples)
            } catch (_: Exception) {
                break
            }
        }
    }

    fun stop() {
        running = false
        thread?.join(500)
        thread = null
        try {
            track?.pause()
            track?.flush()
            track?.stop()
        } catch (_: Exception) {
        }
        try {
            track?.release()
        } catch (_: Exception) {
        }
        track = null
        if (decoderHandle != 0L) {
            OpusCodec.nativeDestroyDecoder(decoderHandle)
            decoderHandle = 0L
        }
        queue.clear()
    }
}

```

---

## Reference Files

The complete reference implementation is in the ON repository (but all critical code is now included above):
- `android/app/src/main/java/com/on/mobile/OnProtocol.kt` — wire format (included in Section 4)
- `android/app/src/main/java/com/on/mobile/OnTransport.kt` — UDP sender/receiver (included in Section 5)
- `android/app/src/main/java/com/on/mobile/HevcEncoder.kt` — HEVC encoder (included in Section 17)
- `android/app/src/main/java/com/on/mobile/HevcDecoder.kt` — HEVC decoder (included in Section 18)
- `android/app/src/main/java/com/on/mobile/NalUnits.kt` — Annex-B helpers (included in Section 19)
- `android/app/src/main/java/com/on/mobile/OnProfile.kt` — profiles (included in Section 20)
- `android/app/src/main/java/com/on/mobile/SenderEngine.kt` — sender orchestration (included in Section 21)
- `android/app/src/main/java/com/on/mobile/ReceiverEngine.kt` — receiver orchestration (included in Section 22)
- `android/app/src/main/java/com/on/mobile/OpusCodec.kt` — Opus JNI (included in Section 23)
- `android/app/src/main/java/com/on/mobile/AudioCapture.kt` — audio capture (included in Section 24)
- `android/app/src/main/java/com/on/mobile/AudioPlayback.kt` — audio playback (included in Section 25)
- `core/include/on_udp.h` — desktop C reference (source of truth for wire format)
- `android/README.md` — build instructions

The complete reference implementation is in the ON repository:
- `android/app/src/main/java/com/on/mobile/OnProtocol.kt` — wire format
- `android/app/src/main/java/com/on/mobile/OnTransport.kt` — UDP sender/receiver
- `android/app/src/main/java/com/on/mobile/HevcEncoder.kt` — HEVC encoder
- `android/app/src/main/java/com/on/mobile/HevcDecoder.kt` — HEVC decoder
- `android/app/src/main/java/com/on/mobile/OpusCodec.kt` — Opus JNI
- `android/app/src/main/java/com/on/mobile/SenderEngine.kt` — sender orchestration
- `android/app/src/main/java/com/on/mobile/ReceiverEngine.kt` — receiver orchestration
- `core/include/on_udp.h` — desktop C reference (source of truth for wire format)
- `android/README.md` — build instructions
