package com.sonyheif.editor.math

import com.sonyheif.editor.model.CurveChannels
import com.sonyheif.editor.model.CurvePoint
import kotlin.math.abs
import kotlin.math.hypot

/**
 * Fritsch-Carlson monotonic cubic Hermite spline evaluator for tone curves.
 * Guarantees C1 continuity with zero overshoot/ringing across flat segments.
 */
object CurveSpline {

    fun evaluateLut(rawPoints: List<CurvePoint>, size: Int = 256): FloatArray {
        val out = FloatArray(size)
        val pts = sanitizePoints(rawPoints)
        val n = pts.size
        if (n < 2) {
            for (i in 0 until size) out[i] = i / (size - 1f)
            return out
        }

        val xs = FloatArray(n) { pts[it].x }
        val ys = FloatArray(n) { pts[it].y }
        val dxs = FloatArray(n - 1) { (xs[it + 1] - xs[it]).coerceAtLeast(1e-5f) }
        val ms = FloatArray(n - 1) { (ys[it + 1] - ys[it]) / dxs[it] }

        val tangents = FloatArray(n)
        tangents[0] = ms[0]
        tangents[n - 1] = ms[n - 2]
        for (i in 1 until n - 1) {
            if (ms[i - 1] * ms[i] <= 0f) {
                tangents[i] = 0f
            } else {
                tangents[i] = 0.5f * (ms[i - 1] + ms[i])
            }
        }

        // Fritsch-Carlson overshoot clamping
        for (i in 0 until n - 1) {
            if (abs(ms[i]) < 1e-6f) {
                tangents[i] = 0f
                tangents[i + 1] = 0f
            } else {
                val a = tangents[i] / ms[i]
                val b = tangents[i + 1] / ms[i]
                val r = hypot(a, b)
                if (r > 3f) {
                    val tau = 3f / r
                    tangents[i] = tau * a * ms[i]
                    tangents[i + 1] = tau * b * ms[i]
                }
            }
        }

        var seg = 0
        for (i in 0 until size) {
            val x = i / (size - 1f)
            if (x <= xs[0]) {
                out[i] = ys[0].coerceIn(0f, 1f)
                continue
            }
            if (x >= xs[n - 1]) {
                out[i] = ys[n - 1].coerceIn(0f, 1f)
                continue
            }
            while (seg < n - 2 && x > xs[seg + 1]) {
                seg++
            }
            val h = dxs[seg]
            val t = ((x - xs[seg]) / h).coerceIn(0f, 1f)
            val t2 = t * t
            val t3 = t2 * t
            val h00 = 2f * t3 - 3f * t2 + 1f
            val h10 = t3 - 2f * t2 + t
            val h01 = -2f * t3 + 3f * t2
            val h11 = t3 - t2
            val y = h00 * ys[seg] + h10 * h * tangents[seg] + h01 * ys[seg + 1] + h11 * h * tangents[seg + 1]
            out[i] = y.coerceIn(0f, 1f)
        }
        return out
    }

    fun buildRgbaLut256(channels: CurveChannels): FloatArray {
        val r = evaluateLut(channels.red, 256)
        val g = evaluateLut(channels.green, 256)
        val b = evaluateLut(channels.blue, 256)
        val m = evaluateLut(channels.master, 256)
        val rgba = FloatArray(256 * 4)
        for (i in 0 until 256) {
            val off = i * 4
            rgba[off] = r[i]
            rgba[off + 1] = g[i]
            rgba[off + 2] = b[i]
            rgba[off + 3] = m[i]
        }
        return rgba
    }

    fun sanitizePoints(raw: List<CurvePoint>): List<CurvePoint> {
        if (raw.isEmpty()) return CurveChannels.defaultCurve()
        val sorted = raw
            .map { CurvePoint(it.x.coerceIn(0f, 1f), it.y.coerceIn(0f, 1f)) }
            .sortedBy { it.x }
        val deduped = mutableListOf<CurvePoint>()
        for (p in sorted) {
            if (deduped.isEmpty() || abs(p.x - deduped.last().x) >= 0.005f) {
                deduped.add(p)
            } else {
                deduped[deduped.lastIndex] = p
            }
        }
        if (deduped.size == 1) {
            val only = deduped[0]
            return if (only.x < 0.5f) listOf(only, CurvePoint(1f, 1f)) else listOf(CurvePoint(0f, 0f), only)
        }
        return deduped
    }
}
