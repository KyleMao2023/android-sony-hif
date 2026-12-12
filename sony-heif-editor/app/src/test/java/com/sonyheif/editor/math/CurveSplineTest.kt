package com.sonyheif.editor.math

import com.sonyheif.editor.model.CurveChannels
import com.sonyheif.editor.model.CurvePoint
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.abs

class CurveSplineTest {

    @Test
    fun identityCurveMatchesLinearRamp() {
        val lut = CurveSpline.evaluateLut(CurveChannels.defaultCurve(), 256)
        assertEquals(256, lut.size)
        for (i in 0 until 256) {
            assertEquals(i / 255f, lut[i], 1e-4f)
        }
    }

    @Test
    fun sCurveRemainsStrictlyMonotonicAndBounded() {
        val pts = listOf(
            CurvePoint(0f, 0f),
            CurvePoint(0.25f, 0.16f),
            CurvePoint(0.75f, 0.86f),
            CurvePoint(1f, 1f),
        )
        val lut = CurveSpline.evaluateLut(pts, 256)
        assertEquals(0f, lut.first(), 1e-4f)
        assertEquals(1f, lut.last(), 1e-4f)
        for (i in 1 until lut.size) {
            assertTrue("LUT must be non-decreasing at $i: ${lut[i - 1]} -> ${lut[i]}", lut[i] >= lut[i - 1] - 1e-6f)
            assertTrue(lut[i] in 0f..1f)
        }
        assertTrue(lut[64] < 0.25f)
        assertTrue(lut[192] > 0.75f)
    }

    @Test
    fun flatPlateauCausesZeroOvershoot() {
        val pts = listOf(
            CurvePoint(0f, 0.5f),
            CurvePoint(0.5f, 0.5f),
            CurvePoint(1f, 1f),
        )
        val lut = CurveSpline.evaluateLut(pts, 256)
        for (i in 0..128) {
            assertTrue("Flat segment overshoot at $i: ${lut[i]}", abs(lut[i] - 0.5f) < 1e-4f)
        }
    }

    @Test
    fun unsortedPointsAreSanitized() {
        val pts = listOf(
            CurvePoint(0.8f, 0.9f),
            CurvePoint(0.2f, 0.1f),
            CurvePoint(1f, 1f),
            CurvePoint(0f, 0f),
        )
        val sanitized = CurveSpline.sanitizePoints(pts)
        assertEquals(4, sanitized.size)
        assertEquals(0f, sanitized[0].x, 1e-4f)
        assertEquals(0.2f, sanitized[1].x, 1e-4f)
        assertEquals(0.8f, sanitized[2].x, 1e-4f)
        assertEquals(1f, sanitized[3].x, 1e-4f)
    }
}
