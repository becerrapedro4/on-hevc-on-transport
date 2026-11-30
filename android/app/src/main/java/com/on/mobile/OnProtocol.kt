package com.on.mobile

import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * ON v1 wire format (LAN profile), byte-for-byte compatible with
 * core/include/on_udp.h in the ON repository.
 *
 * Datagram layout:
 *   18-byte ON header + payload
 *
 * DATA payload layout:
 *   10-byte fragment header + encoded bytes
 */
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

    /** Default ON UDP port used by the desktop sender/receiver. */
    const val DEFAULT_PORT = 5000

    data class Header(
        val type: Int,
        val streamId: Int,
        val frameId: Int,
        val seqNum: Long,
        val timestampMs: Long,
        val payloadLength: Int
    )

    data class FragmentHeader(
        val index: Int,
        val count: Int,
        val frameSize: Int,
        val flags: Int
    )

    /** Stream description sent with SESSION_INIT so receivers can configure decoders. */
    data class SessionInfo(
        val width: Int,
        val height: Int,
        val fps: Int,
        val audioSampleRate: Int,
        val audioChannels: Int
    )

    fun buildHeader(
        type: Int,
        streamId: Int,
        frameId: Int,
        seqNum: Long,
        timestampMs: Long,
        payloadLength: Int
    ): ByteArray {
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
        buffer.position(offset + 8) // frame id is 24-bit and was read manually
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
        buffer.put('O'.code.toByte())
        buffer.put('N'.code.toByte())
        buffer.put('M'.code.toByte())
        buffer.put('1'.code.toByte())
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
            payload[2] != 'M'.code.toByte() || payload[3] != '1'.code.toByte()
        ) {
            return null
        }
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
