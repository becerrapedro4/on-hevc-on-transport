package com.on.mobile

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

class OnProtocolTest {

    @Test
    fun headerMatchesOnV1Layout() {
        val bytes = OnProtocol.buildHeader(
            type = OnProtocol.TYPE_DATA,
            streamId = 1,
            frameId = 0x010203,
            seqNum = 0x0A0B0C0D,
            timestampMs = 0x11223344,
            payloadLength = 1180
        )
        assertEquals(18, bytes.size)
        assertEquals(1, bytes[0].toInt())
        assertEquals(0, bytes[1].toInt())
        assertEquals(1, bytes[2].toInt())
        assertEquals(0, bytes[3].toInt())
        assertEquals(1, bytes[4].toInt())
        assertEquals(1, bytes[5].toInt())
        assertEquals(2, bytes[6].toInt())
        assertEquals(3, bytes[7].toInt())
        assertEquals(0x0A, bytes[8].toInt())
        assertEquals(0x0D, bytes[11].toInt())
        assertEquals(0x11, bytes[12].toInt())
        assertEquals(0x44, bytes[15].toInt())
        assertEquals(0x04, bytes[16].toInt())
        assertEquals(0x9C, bytes[17].toInt() and 0xFF)
    }

    @Test
    fun headerRoundTrip() {
        val bytes = OnProtocol.buildHeader(
            OnProtocol.TYPE_SESSION_INIT, 2, 0xFFFFFF, 4_294_967_295L, 123_456L, 14
        ) + ByteArray(14)
        val header = OnProtocol.parseHeader(bytes)
        assertNotNull(header)
        assertEquals(OnProtocol.TYPE_SESSION_INIT, header!!.type)
        assertEquals(2, header.streamId)
        assertEquals(0xFFFFFF, header.frameId)
        assertEquals(4_294_967_295L, header.seqNum)
        assertEquals(123_456L, header.timestampMs)
        assertEquals(14, header.payloadLength)
    }

    @Test
    fun headerRejectsBadVersionAndShortPayload() {
        val bytes = OnProtocol.buildHeader(OnProtocol.TYPE_DATA, 1, 0, 0, 0, 10)
        bytes[0] = 2
        assertNull(OnProtocol.parseHeader(bytes))

        val truncated = OnProtocol.buildHeader(OnProtocol.TYPE_DATA, 1, 0, 0, 0, 1190)
        assertNull(OnProtocol.parseHeader(truncated))
    }

    @Test
    fun fragmentHeaderRoundTrip() {
        val bytes = OnProtocol.buildFragmentHeader(3, 7, 123_456, OnProtocol.FLAG_KEYFRAME)
        assertEquals(10, bytes.size)
        val fragment = OnProtocol.parseFragmentHeader(bytes, 0)
        assertEquals(3, fragment.index)
        assertEquals(7, fragment.count)
        assertEquals(123_456, fragment.frameSize)
        assertEquals(OnProtocol.FLAG_KEYFRAME, fragment.flags)
    }

    @Test
    fun sessionInfoRoundTrip() {
        val info = OnProtocol.SessionInfo(1920, 1080, 60, 48_000, 2)
        val bytes = OnProtocol.buildSessionInfo(info)
        assertEquals(14, bytes.size)
        assertArrayEquals(byteArrayOf(0x4F, 0x4E, 0x4D, 0x31), bytes.copyOfRange(0, 4))
        assertEquals(info, OnProtocol.parseSessionInfo(bytes))
    }

    @Test
    fun fragmentingA3000ByteAccessUnitProducesThreeChunks() {
        val accessUnit = ByteArray(3000) { (it % 251).toByte() }
        val count = (accessUnit.size + OnProtocol.MAX_CHUNK - 1) / OnProtocol.MAX_CHUNK
        assertEquals(3, count)

        var rebuilt = ByteArray(0)
        for (index in 0 until count) {
            val offset = index * OnProtocol.MAX_CHUNK
            val chunk = minOf(OnProtocol.MAX_CHUNK, accessUnit.size - offset)
            val frag = OnProtocol.parseFragmentHeader(
                OnProtocol.buildFragmentHeader(index, count, accessUnit.size, 0), 0
            )
            assertEquals(index, frag.index)
            assertEquals(count, frag.count)
            assertEquals(accessUnit.size, frag.frameSize)
            rebuilt += accessUnit.copyOfRange(offset, offset + chunk)
        }
        assertArrayEquals(accessUnit, rebuilt)
    }
}
