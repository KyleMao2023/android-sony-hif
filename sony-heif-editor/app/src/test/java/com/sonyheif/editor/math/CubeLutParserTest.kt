package com.sonyheif.editor.math

import org.junit.Assert.assertEquals
import org.junit.Test

class CubeLutParserTest {

    @Test
    fun parsesValid3dCubeLutWithCommentsAndDomain() {
        val cube = """
            # Sony creative film look
            TITLE "Test Film"
            LUT_3D_SIZE 2
            DOMAIN_MIN 0.0 0.0 0.0
            DOMAIN_MAX 2.0 2.0 2.0

            0.0 0.0 0.0
            2.0 0.0 0.0
            0.0 2.0 0.0
            2.0 2.0 0.0
            0.0 0.0 2.0
            2.0 0.0 2.0
            0.0 2.0 2.0
            2.0 2.0 2.0
        """.trimIndent()

        val parsed = CubeLutParser.parse(cube.byteInputStream())
        assertEquals("Test Film", parsed.title)
        assertEquals(2, parsed.size)
        assertEquals(8 * 4, parsed.rgba.size)
        // Entry 1 (R=2.0 normalized to 1.0)
        assertEquals(1f, parsed.rgba[4], 1e-5f)
        assertEquals(0f, parsed.rgba[5], 1e-5f)
        assertEquals(0f, parsed.rgba[6], 1e-5f)
        assertEquals(1f, parsed.rgba[7], 1e-5f)
    }

    @Test(expected = IllegalStateException::class)
    fun rejects1dCubeLut() {
        val cube = """
            LUT_1D_SIZE 4
            0.0 0.0 0.0
            1.0 1.0 1.0
        """.trimIndent()
        CubeLutParser.parse(cube.byteInputStream())
    }

    @Test(expected = IllegalArgumentException::class)
    fun rejectsTruncatedCubeEntries() {
        val cube = """
            LUT_3D_SIZE 2
            0.0 0.0 0.0
            1.0 1.0 1.0
        """.trimIndent()
        CubeLutParser.parse(cube.byteInputStream())
    }
}
