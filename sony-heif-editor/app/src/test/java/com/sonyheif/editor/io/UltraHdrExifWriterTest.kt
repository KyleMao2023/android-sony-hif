package com.sonyheif.editor.io

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.ByteArrayOutputStream

class UltraHdrExifWriterTest {

    @Test
    fun injectExifPreservesApp1XmpAndMpfSecondaryGainmapOffset() {
        val primaryBody = byteArrayOf(
            0xFF.toByte(), 0xDA.toByte(), 0x00, 0x04, 0x01, 0x02, 0x55,
            0xFF.toByte(), 0xD9.toByte(),
        )
        val gainmapJpeg = byteArrayOf(
            0xFF.toByte(), 0xD8.toByte(),
            0xFF.toByte(), 0xDA.toByte(), 0x00, 0x04, 0x01, 0x02, 0x33,
            0xFF.toByte(), 0xD9.toByte(),
        )

        val xmpPayload = "http://ns.adobe.com/xap/1.0/\u0000<xmp/>".toByteArray()
        val xmpSeg = buildAppSegment(0xE1, xmpPayload)

        val oldExifPayload = "Exif\u0000\u0000II*\u0000OLD".toByteArray()
        val oldExifSeg = buildAppSegment(0xE1, oldExifPayload)

        // Build APP2 MPF segment where bytes [8..11] store relative offset from MP header ("II*\0") to secondary SOI
        val mpfHeaderTemplate = ByteArray(16)
        mpfHeaderTemplate[0] = 'M'.code.toByte()
        mpfHeaderTemplate[1] = 'P'.code.toByte()
        mpfHeaderTemplate[2] = 'F'.code.toByte()
        mpfHeaderTemplate[3] = 0
        // MP Endian header starts at payload index 4 ("II*\0")
        mpfHeaderTemplate[4] = 'I'.code.toByte()
        mpfHeaderTemplate[5] = 'I'.code.toByte()
        mpfHeaderTemplate[6] = '*'.code.toByte()
        mpfHeaderTemplate[7] = 0
        // Relative offset from MP Endian header to gainmapJpeg SOI = (16 - 4) + primaryBody.size
        val relOffset = (mpfHeaderTemplate.size - 4) + primaryBody.size
        writeInt32BE(mpfHeaderTemplate, 8, relOffset)
        val mpfSeg = buildAppSegment(0xE2, mpfHeaderTemplate)

        val originalUhdr = ByteArrayOutputStream().apply {
            write(0xFF); write(0xD8) // SOI
            write(xmpSeg)
            write(oldExifSeg)
            write(mpfSeg)
            write(primaryBody)
            write(gainmapJpeg)
        }.toByteArray()

        val newTiff = "II*\u0000\u0008\u0000\u0000\u0000SONY_A7R5_TEST".toByteArray()
        val newApp1 = UltraHdrExifWriter.wrapTiffAsApp1(newTiff)!!

        val spliced = UltraHdrExifWriter.injectExifPreservingMpf(originalUhdr, newApp1)

        // 1. New APP1 Exif must be immediately after SOI
        val extracted = UltraHdrExifWriter.extractApp1ExifSegment(spliced)
        assertNotNull(extracted)
        assertEquals(newApp1.toList(), extracted!!.toList())
        assertEquals(0xFF.toByte(), spliced[2])
        assertEquals(0xE1.toByte(), spliced[3])

        // 2. Old EXIF must be gone, XMP must survive
        val asText = spliced.decodeToString()
        assertTrue(!asText.contains("OLD"))
        assertTrue(asText.contains("http://ns.adobe.com/xap/1.0/"))

        // 3. Locate MPF header inside spliced JPEG and verify relative offset still points to secondary Gainmap SOI (0xFF 0xD8)
        val mpfIdx = indexOfBytes(spliced, "MPF\u0000II*\u0000".toByteArray())
        assertTrue(mpfIdx > 0)
        val mpEndianStart = mpfIdx + 4
        val storedRel = readInt32BE(spliced, mpEndianStart + 4)
        val secondarySoi = mpEndianStart + storedRel
        assertEquals(0xFF.toByte(), spliced[secondarySoi])
        assertEquals(0xD8.toByte(), spliced[secondarySoi + 1])
    }

    private fun buildAppSegment(markerLow: Int, payload: ByteArray): ByteArray {
        val len = payload.size + 2
        return ByteArray(2 + len).apply {
            this[0] = 0xFF.toByte()
            this[1] = markerLow.toByte()
            this[2] = ((len ushr 8) and 0xFF).toByte()
            this[3] = (len and 0xFF).toByte()
            System.arraycopy(payload, 0, this, 4, payload.size)
        }
    }

    private fun writeInt32BE(buf: ByteArray, off: Int, value: Int) {
        buf[off] = ((value ushr 24) and 0xFF).toByte()
        buf[off + 1] = ((value ushr 16) and 0xFF).toByte()
        buf[off + 2] = ((value ushr 8) and 0xFF).toByte()
        buf[off + 3] = (value and 0xFF).toByte()
    }

    private fun readInt32BE(buf: ByteArray, off: Int): Int =
        ((buf[off].toInt() and 0xFF) shl 24) or
            ((buf[off + 1].toInt() and 0xFF) shl 16) or
            ((buf[off + 2].toInt() and 0xFF) shl 8) or
            (buf[off + 3].toInt() and 0xFF)

    private fun indexOfBytes(haystack: ByteArray, needle: ByteArray): Int {
        outer@ for (i in 0..(haystack.size - needle.size)) {
            for (j in needle.indices) {
                if (haystack[i + j] != needle[j]) continue@outer
            }
            return i
        }
        return -1
    }
}
