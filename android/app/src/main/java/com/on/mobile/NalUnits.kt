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

        // Some codecs emit AVCC-style 4-byte big-endian NAL lengths.
        val out = ByteArrayOutputStream(slice.size + 16)
        var i = 0
        while (i + 4 <= slice.size) {
            val len = ((slice[i].toInt() and 0xFF) shl 24) or
                ((slice[i + 1].toInt() and 0xFF) shl 16) or
                ((slice[i + 2].toInt() and 0xFF) shl 8) or
                (slice[i + 3].toInt() and 0xFF)
            if (len <= 0 || i + 4 + len > slice.size) {
                return slice // not length-prefixed after all; use it verbatim
            }
            out.write(START_CODE)
            out.write(slice, i + 4, len)
            i += 4 + len
        }
        if (i != slice.size) return slice
        return out.toByteArray()
    }

    /**
     * Collects VPS/SPS/PPS from an access unit, formatted as Annex-B and
     * terminated so it can be prepended to another Annex-B access unit.
     */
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
