package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.model.HistogramData
import com.sonyheif.editor.ui.theme.StudioColors
import java.util.Locale

@Composable
fun HistogramOverlay(
    histogram: HistogramData?,
    isHdr: Boolean,
    modifier: Modifier = Modifier,
) {
    if (histogram == null) return
    Column(
        modifier = modifier
            .width(136.dp)
            .clip(RoundedCornerShape(10.dp))
            .background(Color(0xAA0C0E14))
            .border(1.dp, Color(0x33FFFFFF), RoundedCornerShape(10.dp))
            .padding(horizontal = 8.dp, vertical = 6.dp),
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(44.dp),
        ) {
            Canvas(modifier = Modifier.fillMaxSize()) {
                val w = size.width
                val h = size.height
                // Find robust 99th-percentile-ish peak across channels so spikes don't crush the graph
                var maxVal = 1
                for (i in 4 until 252) {
                    maxVal = maxOf(maxVal, histogram.r[i], histogram.g[i], histogram.b[i], histogram.luma[i])
                }
                val denom = maxVal.toFloat().coerceAtLeast(1f)

                fun drawChannel(bins: IntArray, color: Color) {
                    val path = Path().apply {
                        moveTo(0f, h)
                        for (i in 0 until 256) {
                            val x = (i / 255f) * w
                            val y = h - ((bins[i] / denom).coerceIn(0f, 1f) * h)
                            lineTo(x, y)
                        }
                        lineTo(w, h)
                        close()
                    }
                    drawPath(path, color = color)
                }

                drawChannel(histogram.r, Color(0x55FF4D4D))
                drawChannel(histogram.g, Color(0x554ADE80))
                drawChannel(histogram.b, Color(0x5538BDF8))
                drawChannel(histogram.luma, Color(0x66FFFFFF))
            }
        }

        if (isHdr) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 2.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text("HDR 高光", style = MaterialTheme.typography.labelSmall)
                Text(
                    text = String.format(Locale.US, "%.1f%%", histogram.hdrPercent),
                    style = MaterialTheme.typography.labelSmall,
                    color = if (histogram.hdrPercent > 0.1f) StudioColors.HdrCyan else StudioColors.TextSecondary,
                )
            }
        }
    }
}
