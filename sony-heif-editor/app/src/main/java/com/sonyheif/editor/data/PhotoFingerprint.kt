package com.sonyheif.editor.data

import android.content.ContentResolver
import android.net.Uri
import java.io.FileInputStream
import java.nio.ByteBuffer
import java.security.MessageDigest

object PhotoFingerprint {
    private const val SAMPLE_BYTES = 65536

    fun compute(resolver: ContentResolver, uri: Uri): String {
        val digest = MessageDigest.getInstance("SHA-256")
        try {
            resolver.openFileDescriptor(uri, "r")?.use { pfd ->
                val statSize = pfd.statSize
                FileInputStream(pfd.fileDescriptor).channel.use { ch ->
                    val actualSize = if (statSize > 0) statSize else ch.size()
                    updateLength(digest, actualSize)
                    val headLen = minOf(SAMPLE_BYTES.toLong(), actualSize).toInt()
                    if (headLen > 0) {
                        val buf = ByteBuffer.allocate(headLen)
                        ch.position(0)
                        while (buf.hasRemaining()) {
                            if (ch.read(buf) <= 0) break
                        }
                        digest.update(buf.array(), 0, buf.position())
                    }
                    if (actualSize > SAMPLE_BYTES) {
                        val tailLen = minOf(SAMPLE_BYTES.toLong(), actualSize - SAMPLE_BYTES).toInt()
                        val buf = ByteBuffer.allocate(tailLen)
                        ch.position(actualSize - tailLen)
                        while (buf.hasRemaining()) {
                            if (ch.read(buf) <= 0) break
                        }
                        digest.update(buf.array(), 0, buf.position())
                    }
                    return toHex24(digest.digest())
                }
            }
        } catch (_: Exception) {
            // Fallback to sequential stream for virtual/non-seekable SAF providers
        }

        resolver.openInputStream(uri)?.use { stream ->
            val buf = ByteArray(16384)
            var total = 0L
            val head = ByteArray(SAMPLE_BYTES)
            var headPos = 0
            val tailRing = ByteArray(SAMPLE_BYTES)
            var tailTotal = 0L
            while (true) {
                val read = stream.read(buf)
                if (read <= 0) break
                total += read
                if (headPos < SAMPLE_BYTES) {
                    val copy = minOf(read, SAMPLE_BYTES - headPos)
                    System.arraycopy(buf, 0, head, headPos, copy)
                    headPos += copy
                }
                for (i in 0 until read) {
                    tailRing[(tailTotal % SAMPLE_BYTES).toInt()] = buf[i]
                    tailTotal++
                }
            }
            updateLength(digest, total)
            digest.update(head, 0, headPos)
            if (total > SAMPLE_BYTES) {
                digest.update(tailRing)
            }
            return toHex24(digest.digest())
        }

        // Last-resort fallback based on URI string
        digest.update(uri.toString().toByteArray(Charsets.UTF_8))
        return toHex24(digest.digest())
    }

    private fun updateLength(digest: MessageDigest, length: Long) {
        val lenBuf = ByteBuffer.allocate(8).putLong(length).array()
        digest.update(lenBuf)
    }

    private fun toHex24(bytes: ByteArray): String {
        val sb = StringBuilder(24)
        for (i in 0 until 12) {
            val v = bytes[i].toInt() and 0xFF
            sb.append("0123456789abcdef"[v ushr 4])
            sb.append("0123456789abcdef"[v and 0x0F])
        }
        return sb.toString()
    }
}
