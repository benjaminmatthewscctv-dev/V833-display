package com.bimo.mirror

import java.io.InputStream
import java.io.OutputStream
import java.nio.ByteBuffer
import java.nio.ByteOrder

/** BIMO framed mirror protocol ("BMR1"): 12-byte header + payload. */
object Proto {
    const val PORT_MIRROR = 5833
    const val PORT_BEACON = 5832
    const val T_JPEG = 1; const val T_HELLO = 2; const val T_PING = 3
    const val T_TOUCH = 4; const val T_KEY = 5; const val T_ACK = 6; const val T_PONG = 7; const val T_BYE = 8
    private val MAGIC = "BMR1".toByteArray()

    fun write(out: OutputStream, type: Int, payload: ByteArray, len: Int = payload.size) {
        val h = ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN)
        h.put(MAGIC); h.put(type.toByte()); h.put(0); h.putShort(0); h.putInt(len)
        out.write(h.array()); out.write(payload, 0, len)
    }

    /** Reads one message; returns (type, payload) or null on EOF/bad magic. */
    fun read(inp: InputStream): Pair<Int, ByteArray>? {
        val h = ByteArray(12)
        if (!readFully(inp, h)) return null
        if (!(h[0] == 'B'.code.toByte() && h[1] == 'M'.code.toByte() && h[2] == 'R'.code.toByte() && h[3] == '1'.code.toByte())) return null
        val bb = ByteBuffer.wrap(h).order(ByteOrder.LITTLE_ENDIAN)
        val type = h[4].toInt() and 0xff
        val len = bb.getInt(8)
        if (len < 0 || len > 4 * 1024 * 1024) return null
        val p = ByteArray(len)
        if (!readFully(inp, p)) return null
        return Pair(type, p)
    }

    private fun readFully(inp: InputStream, b: ByteArray): Boolean {
        var off = 0
        while (off < b.size) {
            val r = inp.read(b, off, b.size - off)
            if (r < 0) return false
            off += r
        }
        return true
    }
}
