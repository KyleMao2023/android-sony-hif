package com.sonyheif.editor.model

import com.sonyheif.editor.math.ToneMappingPresets
import kotlinx.serialization.Serializable

@Serializable
enum class ToneMappingMode(val code: Int, val label: String, val subtitle: String) {
    BT2100_C1(0, "BT.2100", "索尼原彩肩部"),
    ACES_FILMIC(3, "ACES Filmic", "电影标准 RRT/ODT"),
    AGX(1, "AgX", "柔和自然高光"),
    FILMIC(2, "Filmic", "高反差电影"),
    CUSTOM(4, "自定义曲线", "手动编辑 HDR 映射"),
}

@Serializable
data class HslAdjustment(
    val hue: Float = 0f,
    val saturation: Float = 0f,
    val luminance: Float = 0f,
)

@Serializable
data class CurvePoint(
    val x: Float,
    val y: Float,
)

@Serializable
data class CurveChannels(
    val master: List<CurvePoint> = defaultCurve(),
    val red: List<CurvePoint> = defaultCurve(),
    val green: List<CurvePoint> = defaultCurve(),
    val blue: List<CurvePoint> = defaultCurve(),
) {
    fun isIdentity(): Boolean =
        isLine(master) && isLine(red) && isLine(green) && isLine(blue)

    companion object {
        fun defaultCurve(): List<CurvePoint> = listOf(CurvePoint(0f, 0f), CurvePoint(1f, 1f))

        private fun isLine(pts: List<CurvePoint>): Boolean {
            if (pts.size != 2) return false
            return kotlin.math.abs(pts[0].x) < 1e-4f &&
                kotlin.math.abs(pts[0].y) < 1e-4f &&
                kotlin.math.abs(pts[1].x - 1f) < 1e-4f &&
                kotlin.math.abs(pts[1].y - 1f) < 1e-4f
        }
    }
}

@Serializable
data class EditParams(
    // Geometry
    val cropLeft: Float = 0f,
    val cropTop: Float = 0f,
    val cropRight: Float = 1f,
    val cropBottom: Float = 1f,
    val rotQuarter: Int = 0,
    val straightenDeg: Float = 0f,
    val flipH: Boolean = false,
    val flipV: Boolean = false,

    // Light
    val exposure: Float = 0f,      // -3.0 .. +3.0 EV
    val brightness: Float = 0f,    // -1.0 .. +1.0
    val contrast: Float = 0f,      // -1.0 .. +1.0
    val highlights: Float = 0f,    // -1.0 .. +1.0
    val shadows: Float = 0f,       // -1.0 .. +1.0
    val whites: Float = 0f,        // -1.0 .. +1.0
    val blacks: Float = 0f,        // -1.0 .. +1.0

    // Color
    val temp: Float = 0f,          // -1.0 .. +1.0
    val tint: Float = 0f,          // -1.0 .. +1.0
    val vibrance: Float = 0f,      // -1.0 .. +1.0
    val saturation: Float = 0f,    // -1.0 .. +1.0
    val hueShift: Float = 0f,      // -1.0 .. +1.0

    // Curves & 8-band HSL
    val curves: CurveChannels = CurveChannels(),
    val hsl: List<HslAdjustment> = List(8) { HslAdjustment() },

    // Tone Mapping & 3D LUT
    val toneMappingMode: ToneMappingMode = ToneMappingMode.BT2100_C1,
    val shoulderKnee: Float = 0.35f,
    val hdrHeadroom: Float = 4.0f,
    val customToneCurve: List<CurvePoint> = ToneMappingPresets.defaultBt2100Points(),
    val lutName: String? = null,
    val lutStrength: Float = 1.0f,
)

@Serializable
data class HistoryStep(
    val id: String,
    val label: String,
    val timestampMs: Long,
    val params: EditParams,
)

@Serializable
data class EditRecord(
    val fingerprint: String,
    val sourceUri: String,
    val displayName: String,
    val formatTag: String,
    val width: Int,
    val height: Int,
    val isHdr: Boolean,
    val updatedAtMs: Long,
    val activeStepIndex: Int,
    val steps: List<HistoryStep>,
)

data class PhotoMetadata(
    val width: Int,
    val height: Int,
    val bitDepth: Int,
    val chroma: Int,
    val primaries: Int,
    val transfer: Int,
    val isHlg: Boolean,
    val isHdr: Boolean,
    val isHeif: Boolean,
    val hasExif: Boolean,
) {
    fun formatLabel(): String = when {
        isHeif && isHlg -> "10-bit HLG · HIF"
        isHeif && bitDepth >= 10 -> "10-bit · HIF"
        isHeif -> "${bitDepth}-bit · HEIF"
        isHdr -> "Ultra HDR · JPG"
        else -> "8-bit · JPG"
    }

    fun chromaLabel(): String = when (chroma) {
        1 -> "4:2:0"
        2 -> "4:2:2"
        3 -> "4:4:4"
        else -> "RGB"
    }
}

enum class SurfaceCapability(val code: Int, val label: String) {
    SDR_8BIT_SRGB(0, "8-bit sRGB"),
    SDR_8BIT_P3(1, "8-bit P3"),
    SDR_10BIT_P3(2, "10-bit P3"),
    HDR_FP16_SCRGB(3, "FP16 HDR"),
    HDR_10BIT_HLG(4, "10-bit HLG");

    fun isHdrSurface(): Boolean = this == HDR_10BIT_HLG || this == HDR_FP16_SCRGB

    companion object {
        fun fromCode(code: Int): SurfaceCapability =
            entries.firstOrNull { it.code == code } ?: SDR_8BIT_SRGB
    }
}

class HistogramData(
    val r: IntArray,
    val g: IntArray,
    val b: IntArray,
    val luma: IntArray,
    val hdrPercent: Float,
)

enum class AspectRatioPreset(val label: String, val ratio: Float?) {
    FREE("自由", null),
    ORIGINAL("原图", -1f),
    R_1_1("1:1", 1f),
    R_3_2("3:2", 1.5f),
    R_4_3("4:3", 4f / 3f),
    R_16_9("16:9", 16f / 9f),
    R_4_5("4:5", 0.8f),
}

enum class ExportFormat(val label: String, val subtitle: String) {
    ULTRA_HDR_JPEG("Ultra HDR JPEG", "Display P3 底图 + Gainmap（相册/iOS 原生 HDR）"),
    SDR_P3_JPEG("Display P3 JPEG", "广色域 SDR（保留索尼 EXIF）"),
    SDR_SRGB_JPEG("sRGB JPEG", "通用兼容格式（微信/网页最佳一致）"),
}

enum class ExportResolution(val label: String, val maxLongEdge: Int) {
    ORIGINAL("原图 100%", 0),
    LONG_4096("4K · 4096px", 4096),
    LONG_2048("轻享 · 2048px", 2048),
}
