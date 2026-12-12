package com.sonyheif.editor.io

import android.content.Context
import android.graphics.Bitmap
import android.graphics.ColorSpace
import android.graphics.ImageDecoder
import android.net.Uri
import android.provider.OpenableColumns
import com.sonyheif.editor.data.PhotoFingerprint
import com.sonyheif.editor.model.PhotoMetadata
import com.sonyheif.editor.nativebridge.NativeEditorBridge
import java.io.ByteArrayOutputStream

data class LoadedPhoto(
    val uri: Uri,
    val fingerprint: String,
    val displayName: String,
    val metadata: PhotoMetadata,
    val uriExifAttributes: Map<String, String>,
)

object ImageLoader {

    fun queryDisplayName(context: Context, uri: Uri): String {
        context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                val idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                if (idx >= 0) {
                    val name = c.getString(idx)
                    if (!name.isNullOrBlank()) return name
                }
            }
        }
        return uri.lastPathSegment?.substringAfterLast('/') ?: "photo"
    }

    fun loadIntoBridge(
        context: Context,
        uri: Uri,
        bridge: NativeEditorBridge,
        onThumbnailReady: (Bitmap) -> Unit = {},
    ): LoadedPhoto {
        val resolver = context.contentResolver
        val displayName = queryDisplayName(context, uri)
        val fingerprint = PhotoFingerprint.compute(resolver, uri)

        val header = ByteArray(64)
        val headerLen = resolver.openInputStream(uri)?.use { it.read(header) } ?: 0
        val isHeif = headerLen >= 16 && bridge.isHeif(header.copyOf(headerLen))

        if (isHeif) {
            val allBytes = resolver.openInputStream(uri)?.use { input ->
                val bos = ByteArrayOutputStream(maxOf(65536, input.available()))
                val buf = ByteArray(65536)
                while (true) {
                    val n = input.read(buf)
                    if (n <= 0) break
                    bos.write(buf, 0, n)
                }
                bos.toByteArray()
            } ?: error("无法读取文件: $displayName")

            bridge.decodeThumbBitmap(allBytes)?.let { thumb ->
                onThumbnailReady(thumb)
            }
            val meta = bridge.loadHif(allBytes)
            val uriExif = if (!meta.hasExif) UltraHdrExifWriter.readExifAttributes(context, uri) else emptyMap()
            return LoadedPhoto(
                uri = uri,
                fingerprint = fingerprint,
                displayName = displayName,
                metadata = meta,
                uriExifAttributes = uriExif,
            )
        }

        // Standard 8-bit JPG / Ultra HDR JPG / PNG / WebP path via ImageDecoder
        val uriExif = UltraHdrExifWriter.readExifAttributes(context, uri)
        val source = ImageDecoder.createSource(resolver, uri)
        val decodedBmp = ImageDecoder.decodeBitmap(source) { decoder, _, _ ->
            decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
            decoder.isMutableRequired = false
        }

        val argbBmp = if (decodedBmp.config != Bitmap.Config.ARGB_8888) {
            decodedBmp.copy(Bitmap.Config.ARGB_8888, false).also { decodedBmp.recycle() }
        } else {
            decodedBmp
        }

        val csCode = when (argbBmp.colorSpace) {
            ColorSpace.get(ColorSpace.Named.DISPLAY_P3) -> 1
            ColorSpace.get(ColorSpace.Named.BT2020) -> 2
            else -> 0
        }

        val gm = argbBmp.gainmap
        var gmBmpToFree: Bitmap? = null
        val gmScalars: FloatArray?
        val gmBitmap: Bitmap?
        if (gm != null) {
            val contents = gm.gainmapContents
            if (contents.config != Bitmap.Config.ALPHA_8 && contents.config != Bitmap.Config.ARGB_8888) {
                gmBmpToFree = contents.copy(Bitmap.Config.ARGB_8888, false)
                gmBitmap = gmBmpToFree
            } else {
                gmBitmap = contents
            }
            gmScalars = FloatArray(16).apply {
                System.arraycopy(gm.ratioMin, 0, this, 0, 3)
                System.arraycopy(gm.ratioMax, 0, this, 3, 3)
                System.arraycopy(gm.gamma, 0, this, 6, 3)
                System.arraycopy(gm.epsilonSdr, 0, this, 9, 3)
                System.arraycopy(gm.epsilonHdr, 0, this, 12, 3)
                this[15] = gm.displayRatioForFullHdr
            }
        } else {
            gmBitmap = null
            gmScalars = null
        }

        val meta = try {
            bridge.loadBitmap(argbBmp, csCode, gmBitmap, gmScalars)
        } finally {
            gmBmpToFree?.recycle()
            argbBmp.recycle()
        }

        return LoadedPhoto(
            uri = uri,
            fingerprint = fingerprint,
            displayName = displayName,
            metadata = meta,
            uriExifAttributes = uriExif,
        )
    }
}
