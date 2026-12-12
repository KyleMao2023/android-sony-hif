package com.sonyheif.editor.nativebridge

import android.graphics.Bitmap
import android.view.Surface
import com.sonyheif.editor.math.CurveSpline
import com.sonyheif.editor.model.EditParams
import com.sonyheif.editor.model.HistogramData
import com.sonyheif.editor.model.PhotoMetadata
import com.sonyheif.editor.model.SurfaceCapability
import com.sonyheif.editor.model.ToneMappingMode

class NativeExportBundle(
    val baseBitmap: Bitmap,
    val gainmapBitmap: Bitmap?,
    val gainmapMaxRatio: Float,
)

fun interface ExportProgressListener {
    fun onProgress(doneTiles: Int, totalTiles: Int)
}

class NativeEditorBridge {
    private var handle: Long = nativeCreate()

    companion object {
        init {
            System.loadLibrary("sony_editor")
        }

        fun isHeifHeader(header: ByteArray): Boolean = nativeIsHeif(header)

        @JvmStatic
        private external fun nativeIsHeif(header: ByteArray): Boolean
    }

    fun isHeif(header: ByteArray): Boolean = nativeIsHeif(header)

    fun decodeThumbBitmap(bytes: ByteArray): Bitmap? = nativeDecodeThumbBitmap(bytes)

    fun loadHif(bytes: ByteArray): PhotoMetadata {
        check(handle != 0L) { "NativeEditorBridge closed" }
        val arr = nativeLoadHif(handle, bytes)
        return PhotoMetadata(
            width = arr[0],
            height = arr[1],
            bitDepth = arr[2],
            chroma = arr[3],
            primaries = arr[4],
            transfer = arr[5],
            isHlg = arr[6] != 0,
            isHdr = arr[7] != 0,
            isHeif = arr[8] != 0,
            hasExif = arr[9] != 0,
        )
    }

    fun loadBitmap(
        bitmap: Bitmap,
        colorSpaceCode: Int,
        gainmapBitmap: Bitmap?,
        gainmapScalars: FloatArray?,
    ): PhotoMetadata {
        check(handle != 0L) { "NativeEditorBridge closed" }
        val arr = nativeLoadBitmap(handle, bitmap, colorSpaceCode, gainmapBitmap, gainmapScalars)
        return PhotoMetadata(
            width = arr[0],
            height = arr[1],
            bitDepth = arr[2],
            chroma = arr[3],
            primaries = arr[4],
            transfer = arr[5],
            isHlg = arr[6] != 0,
            isHdr = arr[7] != 0,
            isHeif = arr[8] != 0,
            hasExif = arr[9] != 0,
        )
    }

    fun getExifTiff(): ByteArray? {
        if (handle == 0L) return null
        return nativeGetExifTiff(handle)
    }

    fun attachSurface(surface: Surface, requestHdrSurface: Boolean): SurfaceCapability {
        if (handle == 0L) return SurfaceCapability.SDR_8BIT_SRGB
        return SurfaceCapability.fromCode(nativeAttachSurface(handle, surface, requestHdrSurface))
    }

    fun resizeSurface(width: Int, height: Int) {
        if (handle != 0L) nativeResizeSurface(handle, width, height)
    }

    fun detachSurface() {
        if (handle != 0L) nativeDetachSurface(handle)
    }

    fun uploadProxy() {
        if (handle != 0L) nativeUploadProxy(handle)
    }

    fun updateCurveLut(rgba256x4: FloatArray?) {
        if (handle != 0L) nativeUpdateCurveLut(handle, rgba256x4)
    }

    fun updateToneMapLut(lut256: FloatArray?) {
        if (handle != 0L) nativeUpdateToneMapLut(handle, lut256)
    }

    fun update3dLut(size: Int, rgbaLut: FloatArray?) {
        if (handle != 0L) nativeUpdate3dLut(handle, size, rgbaLut)
    }

    fun renderFrame(
        params: EditParams,
        zoom: Float,
        panX: Float,
        panY: Float,
        bypassCrop: Boolean,
        bypassEdits: Boolean,
        hdrPreviewEnabled: Boolean,
        displayHdrRatio: Float,
    ): Boolean {
        if (handle == 0L) return false
        val (floats, ints) = packParams(
            params = params,
            zoom = zoom,
            panX = panX,
            panY = panY,
            bypassCrop = bypassCrop,
            bypassEdits = bypassEdits,
            hdrPreviewEnabled = hdrPreviewEnabled,
            displayHdrRatio = displayHdrRatio,
        )
        return nativeRenderFrame(handle, floats, ints)
    }

    fun computeHistogram(
        params: EditParams,
        hdrPreviewEnabled: Boolean,
        displayHdrRatio: Float,
    ): HistogramData? {
        if (handle == 0L) return null
        val (floats, ints) = packParams(
            params = params,
            zoom = 1f,
            panX = 0f,
            panY = 0f,
            bypassCrop = false,
            bypassEdits = false,
            hdrPreviewEnabled = hdrPreviewEnabled,
            displayHdrRatio = displayHdrRatio,
        )
        val raw = nativeComputeHistogram(handle, floats, ints) ?: return null
        if (raw.size < 1025) return null
        return HistogramData(
            r = raw.copyOfRange(0, 256),
            g = raw.copyOfRange(256, 512),
            b = raw.copyOfRange(512, 768),
            luma = raw.copyOfRange(768, 1024),
            hdrPercent = raw[1024] / 100f,
        )
    }

    fun export(
        params: EditParams,
        lutSize: Int,
        lutRgba: FloatArray?,
        maxLongEdge: Int,
        colorSpaceMode: Int,
        generateGainmap: Boolean,
        progressListener: ExportProgressListener?,
    ): NativeExportBundle {
        check(handle != 0L) { "NativeEditorBridge closed" }
        val (floats, ints) = packParams(
            params = params,
            zoom = 1f,
            panX = 0f,
            panY = 0f,
            bypassCrop = false,
            bypassEdits = false,
            hdrPreviewEnabled = true,
            displayHdrRatio = params.hdrHeadroom,
        )
        val curveLut = if (params.curves.isIdentity()) null else CurveSpline.buildRgbaLut256(params.curves)
        val toneMapLut = if (params.toneMappingMode == ToneMappingMode.CUSTOM) {
            CurveSpline.evaluateLut(params.customToneCurve, 256)
        } else {
            null
        }
        return nativeExport(
            handle,
            floats,
            ints,
            curveLut,
            toneMapLut,
            lutSize,
            lutRgba,
            maxLongEdge,
            colorSpaceMode,
            generateGainmap,
            progressListener,
        )
    }

    fun close() {
        if (handle != 0L) {
            nativeDestroy(handle)
            handle = 0L
        }
    }

    private fun packParams(
        params: EditParams,
        zoom: Float,
        panX: Float,
        panY: Float,
        bypassCrop: Boolean,
        bypassEdits: Boolean,
        hdrPreviewEnabled: Boolean,
        displayHdrRatio: Float,
    ): Pair<FloatArray, IntArray> {
        val f = FloatArray(48)
        f[0] = params.cropLeft
        f[1] = params.cropTop
        f[2] = params.cropRight
        f[3] = params.cropBottom
        f[4] = params.straightenDeg
        f[5] = zoom
        f[6] = panX
        f[7] = panY
        f[8] = displayHdrRatio
        f[9] = params.exposure
        f[10] = params.brightness
        f[11] = params.contrast
        f[12] = params.highlights
        f[13] = params.shadows
        f[14] = params.whites
        f[15] = params.blacks
        f[16] = params.temp
        f[17] = params.tint
        f[18] = params.vibrance
        f[19] = params.saturation
        f[20] = params.hueShift
        for (k in 0 until 8) {
            val h = params.hsl.getOrNull(k)
            f[21 + k] = h?.hue ?: 0f
            f[29 + k] = h?.saturation ?: 0f
            f[37 + k] = h?.luminance ?: 0f
        }
        f[45] = params.shoulderKnee
        f[46] = params.hdrHeadroom
        f[47] = params.lutStrength

        val i = intArrayOf(
            params.rotQuarter,
            if (params.flipH) 1 else 0,
            if (params.flipV) 1 else 0,
            if (bypassCrop) 1 else 0,
            if (bypassEdits) 1 else 0,
            if (hdrPreviewEnabled) 1 else 0,
            params.toneMappingMode.code,
        )
        return f to i
    }

    private external fun nativeCreate(): Long
    private external fun nativeDestroy(handle: Long)
    private external fun nativeDecodeThumbBitmap(bytes: ByteArray): Bitmap?
    private external fun nativeLoadHif(handle: Long, bytes: ByteArray): IntArray
    private external fun nativeLoadBitmap(
        handle: Long,
        bitmap: Bitmap,
        colorSpaceCode: Int,
        gainmapBitmap: Bitmap?,
        gainmapScalars: FloatArray?,
    ): IntArray
    private external fun nativeGetExifTiff(handle: Long): ByteArray?
    private external fun nativeAttachSurface(handle: Long, surface: Surface, requestHdrSurface: Boolean): Int
    private external fun nativeResizeSurface(handle: Long, width: Int, height: Int)
    private external fun nativeDetachSurface(handle: Long)
    private external fun nativeUploadProxy(handle: Long)
    private external fun nativeUpdateCurveLut(handle: Long, rgba256x4: FloatArray?)
    private external fun nativeUpdateToneMapLut(handle: Long, lut256: FloatArray?)
    private external fun nativeUpdate3dLut(handle: Long, size: Int, rgbaLut: FloatArray?)
    private external fun nativeRenderFrame(handle: Long, floats: FloatArray, ints: IntArray): Boolean
    private external fun nativeComputeHistogram(handle: Long, floats: FloatArray, ints: IntArray): IntArray?
    private external fun nativeExport(
        handle: Long,
        floats: FloatArray,
        ints: IntArray,
        curveRgba256x4: FloatArray?,
        toneMapLut256: FloatArray?,
        lutSize: Int,
        lutRgba: FloatArray?,
        maxLongEdge: Int,
        colorSpaceMode: Int,
        generateGainmap: Boolean,
        progressListener: ExportProgressListener?,
    ): NativeExportBundle
}
