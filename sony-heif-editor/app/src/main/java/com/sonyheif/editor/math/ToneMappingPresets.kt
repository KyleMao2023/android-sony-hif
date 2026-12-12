package com.sonyheif.editor.math

import com.sonyheif.editor.model.CurvePoint
import com.sonyheif.editor.model.ToneMappingMode
import kotlin.math.ln
import kotlin.math.pow

object ToneMappingPresets {
    private val LOG_BASE = ln(49.0)
    val SDR_WHITE_X: Float = hdrYToCurveX(1.0f)

    fun hdrYToCurveX(y: Float): Float {
        val clamped = y.coerceIn(0f, 6f)
        return (ln(1.0 + 8.0 * clamped) / LOG_BASE).toFloat().coerceIn(0f, 1f)
    }

    fun curveXToHdrY(x: Float): Float {
        val clamped = x.coerceIn(0f, 1f)
        return ((49.0.pow(clamped.toDouble()) - 1.0) / 8.0).toFloat()
    }

    fun defaultBt2100Points(): List<CurvePoint> = samplePresetPoints(ToneMappingMode.BT2100_C1)

    fun samplePresetPoints(mode: ToneMappingMode, knee: Float = 0.35f): List<CurvePoint> {
        val xs = floatArrayOf(0.0f, 0.23f, 0.42f, SDR_WHITE_X, 0.78f, 1.0f)
        return xs.map { x ->
            val hdrY = curveXToHdrY(x)
            val linOut = when (mode) {
                ToneMappingMode.BT2100_C1,
                ToneMappingMode.CUSTOM -> bt2100Luma(hdrY, knee)
                ToneMappingMode.ACES_FILMIC -> acesFilmicLuma(hdrY)
                ToneMappingMode.AGX -> agxLuma(hdrY)
                ToneMappingMode.FILMIC -> filmicLuma(hdrY)
            }
            CurvePoint(x, srgbOetf(linOut))
        }
    }

    private fun bt2100Luma(y: Float, knee: Float): Float {
        val k = knee.coerceIn(0.10f, 0.85f)
        if (y <= k) return y
        val head = 1f - k
        val d = y - k
        return (k + head * d / (d + head)).coerceIn(0f, 1f)
    }

    private fun acesFilmicLuma(y: Float): Float {
        val v = y.coerceAtLeast(0f)
        val a = v * (v + 0.0245786f) - 0.000090537f
        val b = v * (0.983729f * v + 0.4329510f) + 0.238081f
        return (a / b.coerceAtLeast(1e-5f)).coerceIn(0f, 1f)
    }

    private fun agxLuma(y: Float): Float {
        val v = y.coerceAtLeast(1e-6f)
        val x = ((ln(v.toDouble()) / ln(2.0) + 10.0) / 14.5).toFloat().coerceIn(0f, 1f)
        val x2 = x * x
        val x4 = x2 * x2
        val oetf = (15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 + 0.1191f * x - 0.00232f)
            .coerceIn(0f, 1f)
        return srgbEotf(oetf)
    }

    private fun filmicLuma(y: Float): Float {
        val v = y.coerceAtLeast(0f)
        return ((v * (2.51f * v + 0.03f)) / (v * (2.43f * v + 0.59f) + 0.14f)).coerceIn(0f, 1f)
    }

    private fun srgbOetf(lin: Float): Float {
        val x = lin.coerceIn(0f, 1f)
        return if (x <= 0.0031308f) {
            12.92f * x
        } else {
            (1.055f * x.toDouble().pow(1.0 / 2.4).toFloat() - 0.055f).coerceIn(0f, 1f)
        }
    }

    private fun srgbEotf(v: Float): Float {
        val x = v.coerceIn(0f, 1f)
        return if (x <= 0.04045f) {
            x / 12.92f
        } else {
            ((x + 0.055f) / 1.055f).toDouble().pow(2.4).toFloat()
        }
    }
}
