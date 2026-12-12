package com.sonyheif.editor.io

import android.content.ContentValues
import android.content.Context
import android.net.Uri
import android.os.Environment
import android.provider.MediaStore
import androidx.exifinterface.media.ExifInterface
import java.io.ByteArrayOutputStream
import java.io.File

object UltraHdrExifWriter {

    private val COPIED_EXIF_TAGS = listOf(
        ExifInterface.TAG_MAKE,
        ExifInterface.TAG_MODEL,
        ExifInterface.TAG_LENS_MAKE,
        ExifInterface.TAG_LENS_MODEL,
        ExifInterface.TAG_LENS_SPECIFICATION,
        ExifInterface.TAG_EXPOSURE_TIME,
        ExifInterface.TAG_F_NUMBER,
        ExifInterface.TAG_APERTURE_VALUE,
        ExifInterface.TAG_SHUTTER_SPEED_VALUE,
        ExifInterface.TAG_PHOTOGRAPHIC_SENSITIVITY,
        ExifInterface.TAG_ISO_SPEED,
        ExifInterface.TAG_FOCAL_LENGTH,
        ExifInterface.TAG_FOCAL_LENGTH_IN_35MM_FILM,
        ExifInterface.TAG_EXPOSURE_BIAS_VALUE,
        ExifInterface.TAG_METERING_MODE,
        ExifInterface.TAG_FLASH,
        ExifInterface.TAG_WHITE_BALANCE,
        ExifInterface.TAG_EXPOSURE_PROGRAM,
        ExifInterface.TAG_EXPOSURE_MODE,
        ExifInterface.TAG_DATETIME,
        ExifInterface.TAG_DATETIME_ORIGINAL,
        ExifInterface.TAG_DATETIME_DIGITIZED,
        ExifInterface.TAG_SUBSEC_TIME,
        ExifInterface.TAG_SUBSEC_TIME_ORIGINAL,
        ExifInterface.TAG_OFFSET_TIME,
        ExifInterface.TAG_OFFSET_TIME_ORIGINAL,
        ExifInterface.TAG_GPS_LATITUDE,
        ExifInterface.TAG_GPS_LATITUDE_REF,
        ExifInterface.TAG_GPS_LONGITUDE,
        ExifInterface.TAG_GPS_LONGITUDE_REF,
        ExifInterface.TAG_GPS_ALTITUDE,
        ExifInterface.TAG_GPS_ALTITUDE_REF,
        ExifInterface.TAG_GPS_TIMESTAMP,
        ExifInterface.TAG_GPS_DATESTAMP,
    )

    // Minimal valid 1x1 baseline grayscale JPEG used as a safe sandbox for ExifInterface
    // attribute encoding, so we never run ExifInterface.saveAttributes() on an Ultra HDR JPEG.
    private val TINY_1X1_JPEG = byteArrayOf(
        0xFF.toByte(), 0xD8.toByte(), 0xFF.toByte(), 0xE0.toByte(), 0x00, 0x10,
        0x4A, 0x46, 0x49, 0x46, 0x00, 0x01, 0x01, 0x01, 0x00, 0x48, 0x00, 0x48, 0x00, 0x00,
        0xFF.toByte(), 0xDB.toByte(), 0x00, 0x43, 0x00,
        0x03, 0x02, 0x02, 0x03, 0x02, 0x02, 0x03, 0x03, 0x03, 0x03, 0x04, 0x03, 0x03, 0x04, 0x05, 0x08,
        0x05, 0x05, 0x04, 0x04, 0x05, 0x0A, 0x07, 0x07, 0x06, 0x08, 0x0C, 0x0A, 0x0C, 0x0C, 0x0B, 0x0A,
        0x0B, 0x0B, 0x0D, 0x0E, 0x12, 0x10, 0x0D, 0x0E, 0x11, 0x0E, 0x0B, 0x0B, 0x10, 0x16, 0x10, 0x11,
        0x13, 0x14, 0x15, 0x15, 0x15, 0x0C, 0x0F, 0x17, 0x18, 0x16, 0x14, 0x18, 0x12, 0x14, 0x15, 0x14,
        0xFF.toByte(), 0xC0.toByte(), 0x00, 0x0B, 0x08, 0x00, 0x01, 0x00, 0x01, 0x01, 0x01, 0x11, 0x00,
        0xFF.toByte(), 0xC4.toByte(), 0x00, 0x1F, 0x00,
        0x00, 0x01, 0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,
        0xFF.toByte(), 0xDA.toByte(), 0x00, 0x08, 0x01, 0x01, 0x00, 0x00, 0x3F, 0x00,
        0x7F, 0x00,
        0xFF.toByte(), 0xD9.toByte()
    )

    fun readExifAttributes(context: Context, uri: Uri): Map<String, String> {
        val map = LinkedHashMap<String, String>()
        runCatching {
            context.contentResolver.openInputStream(uri)?.use { stream ->
                val exif = ExifInterface(stream)
                for (tag in COPIED_EXIF_TAGS) {
                    val value = exif.getAttribute(tag)
                    if (!value.isNullOrEmpty()) {
                        map[tag] = value
                    }
                }
            }
        }
        return map
    }

    /**
     * Wraps raw TIFF EXIF bytes (from HIF) or attribute map into a standard JPEG APP1 Exif segment
     * with updated PixelXDimension/PixelYDimension and normalized Orientation=1.
     */
    fun buildApp1ExifSegment(
        context: Context,
        sourceExifTiff: ByteArray?,
        sourceUriExif: Map<String, String>,
        outWidth: Int,
        outHeight: Int,
    ): ByteArray? {
        val tempFile = File.createTempFile("exif_seed_", ".jpg", context.cacheDir)
        return try {
            val seedBytes = if (sourceExifTiff != null && sourceExifTiff.size >= 8) {
                val app1 = wrapTiffAsApp1(sourceExifTiff)
                if (app1 != null) injectExifPreservingMpf(TINY_1X1_JPEG, app1) else TINY_1X1_JPEG
            } else {
                TINY_1X1_JPEG
            }
            tempFile.writeBytes(seedBytes)

            val exif = ExifInterface(tempFile)
            for ((k, v) in sourceUriExif) {
                exif.setAttribute(k, v)
            }
            exif.setAttribute(ExifInterface.TAG_ORIENTATION, ExifInterface.ORIENTATION_NORMAL.toString())
            exif.setAttribute(ExifInterface.TAG_PIXEL_X_DIMENSION, outWidth.toString())
            exif.setAttribute(ExifInterface.TAG_PIXEL_Y_DIMENSION, outHeight.toString())
            exif.setAttribute(ExifInterface.TAG_IMAGE_WIDTH, outWidth.toString())
            exif.setAttribute(ExifInterface.TAG_IMAGE_LENGTH, outHeight.toString())
            exif.setAttribute(ExifInterface.TAG_SOFTWARE, "Sony HEIF Editor")
            exif.saveAttributes()

            extractApp1ExifSegment(tempFile.readBytes())
        } catch (_: Exception) {
            // Fallback: if ExifInterface fails on unusual maker tags, preserve raw TIFF as-is
            if (sourceExifTiff != null && sourceExifTiff.size >= 8) wrapTiffAsApp1(sourceExifTiff) else null
        } finally {
            tempFile.delete()
        }
    }

    fun wrapTiffAsApp1(tiffBytes: ByteArray): ByteArray? {
        val payloadLen = 6 + tiffBytes.size
        val segLen = 2 + payloadLen
        if (segLen > 0xFFFF) return null
        val out = ByteArray(2 + segLen)
        out[0] = 0xFF.toByte()
        out[1] = 0xE1.toByte()
        out[2] = ((segLen ushr 8) and 0xFF).toByte()
        out[3] = (segLen and 0xFF).toByte()
        out[4] = 'E'.code.toByte()
        out[5] = 'x'.code.toByte()
        out[6] = 'i'.code.toByte()
        out[7] = 'f'.code.toByte()
        out[8] = 0
        out[9] = 0
        System.arraycopy(tiffBytes, 0, out, 10, tiffBytes.size)
        return out
    }

    fun extractApp1ExifSegment(jpegBytes: ByteArray): ByteArray? {
        if (jpegBytes.size < 4 || jpegBytes[0] != 0xFF.toByte() || jpegBytes[1] != 0xD8.toByte()) {
            return null
        }
        var pos = 2
        while (pos + 4 <= jpegBytes.size) {
            if (jpegBytes[pos] != 0xFF.toByte()) break
            while (pos < jpegBytes.size && jpegBytes[pos] == 0xFF.toByte()) pos++
            if (pos >= jpegBytes.size) break
            val marker = jpegBytes[pos].toInt() and 0xFF
            pos++
            if (marker == 0xD9 || marker == 0xDA) break
            if (marker == 0x00 || marker == 0x01 || (marker in 0xD0..0xD7)) continue
            if (pos + 2 > jpegBytes.size) break
            val segLen = ((jpegBytes[pos].toInt() and 0xFF) shl 8) or (jpegBytes[pos + 1].toInt() and 0xFF)
            if (segLen < 2 || pos + segLen > jpegBytes.size) break
            if (marker == 0xE1 && isExifPayload(jpegBytes, pos + 2, segLen - 2)) {
                val totalSeg = ByteArray(2 + segLen)
                totalSeg[0] = 0xFF.toByte()
                totalSeg[1] = 0xE1.toByte()
                System.arraycopy(jpegBytes, pos, totalSeg, 2, segLen)
                return totalSeg
            }
            pos += segLen
        }
        return null
    }

    /**
     * Splices [app1ExifSegment] right after SOI (0xFF 0xD8) while stripping any pre-existing
     * APP1 Exif segment in the primary image. Because APP2 MPF offsets to the secondary Gainmap
     * image are measured relative to the MPF header inside APP2, placing APP1 Exif BEFORE APP2 MPF
     * preserves Ultra HDR Gainmap offsets intact.
     */
    fun injectExifPreservingMpf(jpegBytes: ByteArray, app1ExifSegment: ByteArray): ByteArray {
        require(jpegBytes.size >= 4 && jpegBytes[0] == 0xFF.toByte() && jpegBytes[1] == 0xD8.toByte()) {
            "Not a JPEG stream"
        }
        require(
            app1ExifSegment.size >= 10 &&
                app1ExifSegment[0] == 0xFF.toByte() &&
                app1ExifSegment[1] == 0xE1.toByte()
        ) {
            "Invalid APP1 Exif segment"
        }

        val out = ByteArrayOutputStream(jpegBytes.size + app1ExifSegment.size)
        // SOI
        out.write(0xFF)
        out.write(0xD8)
        // New APP1 Exif immediately after SOI (before APP1 XMP, APP2 ICC, APP2 MPF)
        out.write(app1ExifSegment)

        var pos = 2
        while (pos < jpegBytes.size) {
            if (jpegBytes[pos] != 0xFF.toByte()) {
                out.write(jpegBytes, pos, jpegBytes.size - pos)
                break
            }
            val markerStart = pos
            var mPos = pos + 1
            while (mPos < jpegBytes.size && jpegBytes[mPos] == 0xFF.toByte()) mPos++
            if (mPos >= jpegBytes.size) {
                out.write(jpegBytes, markerStart, jpegBytes.size - markerStart)
                break
            }
            val marker = jpegBytes[mPos].toInt() and 0xFF
            mPos++
            if (marker == 0xDA || marker == 0xD9) {
                // SOS or EOI: copy rest of file verbatim (including secondary Gainmap JPEG!)
                out.write(jpegBytes, markerStart, jpegBytes.size - markerStart)
                break
            }
            if (marker == 0x00 || marker == 0x01 || (marker in 0xD0..0xD7)) {
                out.write(jpegBytes, markerStart, mPos - markerStart)
                pos = mPos
                continue
            }
            if (mPos + 2 > jpegBytes.size) {
                out.write(jpegBytes, markerStart, jpegBytes.size - markerStart)
                break
            }
            val segLen = ((jpegBytes[mPos].toInt() and 0xFF) shl 8) or (jpegBytes[mPos + 1].toInt() and 0xFF)
            val segEnd = mPos + segLen
            if (segLen < 2 || segEnd > jpegBytes.size) {
                out.write(jpegBytes, markerStart, jpegBytes.size - markerStart)
                break
            }
            if (marker == 0xE1 && isExifPayload(jpegBytes, mPos + 2, segLen - 2)) {
                // Strip old primary APP1 Exif; keep APP1 XMP & everything else
                pos = segEnd
                continue
            }
            out.write(jpegBytes, markerStart, segEnd - markerStart)
            pos = segEnd
        }
        return out.toByteArray()
    }

    fun saveJpegToMediaStore(
        context: Context,
        displayName: String,
        jpegBytes: ByteArray,
    ): Uri {
        val resolver = context.contentResolver
        val values = ContentValues().apply {
            put(MediaStore.Images.Media.DISPLAY_NAME, displayName)
            put(MediaStore.Images.Media.MIME_TYPE, "image/jpeg")
            put(
                MediaStore.Images.Media.RELATIVE_PATH,
                "${Environment.DIRECTORY_PICTURES}/SonyHeifEditor",
            )
            put(MediaStore.Images.Media.IS_PENDING, 1)
        }
        val uri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values)
            ?: error("Failed to create MediaStore entry")
        try {
            resolver.openOutputStream(uri)?.use { os ->
                os.write(jpegBytes)
            } ?: error("Failed to open output stream for $uri")
            values.clear()
            values.put(MediaStore.Images.Media.IS_PENDING, 0)
            resolver.update(uri, values, null, null)
            return uri
        } catch (t: Throwable) {
            resolver.delete(uri, null, null)
            throw t
        }
    }

    private fun isExifPayload(buf: ByteArray, offset: Int, len: Int): Boolean {
        return len >= 6 &&
            buf[offset] == 'E'.code.toByte() &&
            buf[offset + 1] == 'x'.code.toByte() &&
            buf[offset + 2] == 'i'.code.toByte() &&
            buf[offset + 3] == 'f'.code.toByte() &&
            buf[offset + 4] == 0.toByte() &&
            buf[offset + 5] == 0.toByte()
    }
}
