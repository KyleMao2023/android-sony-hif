package com.sonyheif.editor.math

import java.io.BufferedReader
import java.io.InputStream
import java.io.InputStreamReader

data class CubeLutData(
    val title: String?,
    val size: Int,
    val rgba: FloatArray,
)

object CubeLutParser {

    fun parse(inputStream: InputStream, fallbackTitle: String? = null): CubeLutData {
        val reader = BufferedReader(InputStreamReader(inputStream, Charsets.UTF_8))
        var title: String? = fallbackTitle
        var size = -1
        val domainMin = floatArrayOf(0f, 0f, 0f)
        val domainMax = floatArrayOf(1f, 1f, 1f)
        val entries = ArrayList<Float>(33 * 33 * 33 * 3)

        reader.forEachLine { rawLine ->
            val line = rawLine.substringBefore('#').trim()
            if (line.isEmpty()) return@forEachLine

            val tokens = line.split(Regex("\\s+"))
            when (tokens[0].uppercase()) {
                "TITLE" -> {
                    val t = line.substringAfter("TITLE", "").trim().trim('"')
                    if (t.isNotEmpty()) title = t
                }
                "LUT_3D_SIZE" -> {
                    require(tokens.size >= 2) { "Invalid LUT_3D_SIZE" }
                    size = tokens[1].toIntOrNull() ?: error("Invalid LUT_3D_SIZE integer")
                    require(size in 2..65) { "Unsupported 3D LUT size: $size" }
                }
                "LUT_1D_SIZE" -> {
                    error("1D .cube LUTs are not supported; please import a 3D LUT")
                }
                "DOMAIN_MIN" -> {
                    if (tokens.size >= 4) {
                        domainMin[0] = tokens[1].toFloatOrNull() ?: 0f
                        domainMin[1] = tokens[2].toFloatOrNull() ?: 0f
                        domainMin[2] = tokens[3].toFloatOrNull() ?: 0f
                    }
                }
                "DOMAIN_MAX" -> {
                    if (tokens.size >= 4) {
                        domainMax[0] = tokens[1].toFloatOrNull() ?: 1f
                        domainMax[1] = tokens[2].toFloatOrNull() ?: 1f
                        domainMax[2] = tokens[3].toFloatOrNull() ?: 1f
                    }
                }
                else -> {
                    if (tokens.size >= 3) {
                        val r = tokens[0].toFloatOrNull()
                        val g = tokens[1].toFloatOrNull()
                        val b = tokens[2].toFloatOrNull()
                        if (r != null && g != null && b != null) {
                            entries.add(normalize(r, domainMin[0], domainMax[0]))
                            entries.add(normalize(g, domainMin[1], domainMax[1]))
                            entries.add(normalize(b, domainMin[2], domainMax[2]))
                        }
                    }
                }
            }
        }

        require(size in 2..65) { "Missing LUT_3D_SIZE in .cube file" }
        val expectedTriplets = size * size * size
        require(entries.size == expectedTriplets * 3) {
            "Expected $expectedTriplets RGB entries for ${size}^3 LUT, found ${entries.size / 3}"
        }

        // Pack into RGBA floats (R varies fastest, matching OpenGL GL_TEXTURE_3D)
        val rgba = FloatArray(expectedTriplets * 4)
        for (i in 0 until expectedTriplets) {
            val s = i * 3
            val d = i * 4
            rgba[d] = entries[s]
            rgba[d + 1] = entries[s + 1]
            rgba[d + 2] = entries[s + 2]
            rgba[d + 3] = 1f
        }
        return CubeLutData(title = title, size = size, rgba = rgba)
    }

    private fun normalize(v: Float, minV: Float, maxV: Float): Float {
        val span = maxV - minV
        if (kotlin.math.abs(span) < 1e-6f) return v.coerceIn(0f, 1f)
        return ((v - minV) / span).coerceIn(0f, 1f)
    }
}
