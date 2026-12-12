package com.sonyheif.editor.math

import com.sonyheif.editor.model.ToneMappingMode
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class ToneMappingPresetsTest {

    @Test
    fun logHdrAxisMapsSdrWhiteAndMaxHeadroomAccurately() {
        assertEquals(0f, ToneMappingPresets.hdrYToCurveX(0f), 1e-5f)
        assertEquals(1f, ToneMappingPresets.hdrYToCurveX(6f), 1e-5f)
        assertEquals(0.56484f, ToneMappingPresets.SDR_WHITE_X, 1e-3f)
        assertEquals(1f, ToneMappingPresets.curveXToHdrY(ToneMappingPresets.SDR_WHITE_X), 1e-4f)
    }

    @Test
    fun allPresetCurvesAreMonotonicAndBounded() {
        for (mode in listOf(
            ToneMappingMode.BT2100_C1,
            ToneMappingMode.ACES_FILMIC,
            ToneMappingMode.AGX,
            ToneMappingMode.FILMIC,
        )) {
            val pts = ToneMappingPresets.samplePresetPoints(mode)
            assertEquals(6, pts.size)
            assertEquals(0f, pts.first().x, 1e-5f)
            assertEquals(1f, pts.last().x, 1e-5f)
            val lut = CurveSpline.evaluateLut(pts, 256)
            for (i in 1 until lut.size) {
                assertTrue(
                    "${mode.name} LUT must stay monotonic at $i: ${lut[i - 1]} -> ${lut[i]}",
                    lut[i] >= lut[i - 1] - 1e-5f,
                )
                assertTrue(lut[i] in 0f..1f)
            }
            assertTrue("${mode.name} top highlight should exceed 0.75", lut.last() > 0.75f)
        }
    }
}
