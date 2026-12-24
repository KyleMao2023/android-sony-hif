package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathEffect
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.math.CurveSpline
import com.sonyheif.editor.math.ToneMappingPresets
import com.sonyheif.editor.model.CurvePoint
import com.sonyheif.editor.model.ToneMappingMode
import com.sonyheif.editor.ui.theme.StudioColors
import kotlin.math.abs

@Composable
fun ToneMapCurveEditor(
    points: List<CurvePoint>,
    shoulderKnee: Float,
    onPointsChange: (List<CurvePoint>) -> Unit,
    onPointsCommit: () -> Unit,
) {
    val latestPoints by rememberUpdatedState(points)
    var dragIndex by remember { mutableIntStateOf(-1) }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 6.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            val colors = MaterialTheme.colorScheme
            Text("模板:", style = MaterialTheme.typography.labelSmall, color = colors.onSurfaceVariant)
            listOf(
                ToneMappingMode.BT2100_C1 to "载入 BT.2100",
                ToneMappingMode.ACES_FILMIC to "载入 ACES",
                ToneMappingMode.AGX to "载入 AgX",
                ToneMappingMode.FILMIC to "载入 Filmic",
            ).forEach { (mode, label) ->
                Box(
                    modifier = Modifier
                        .clip(CircleShape)
                        .background(colors.surfaceContainerHigh)
                        .border(1.dp, colors.outlineVariant, CircleShape)
                        .clickable {
                            onPointsChange(ToneMappingPresets.samplePresetPoints(mode, shoulderKnee))
                            onPointsCommit()
                        }
                        .padding(horizontal = 10.dp, vertical = 5.dp),
                ) {
                    Text(label, style = MaterialTheme.typography.labelSmall, color = colors.onSurface)
                }
            }
        }

        Spacer(Modifier.height(6.dp))

        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(176.dp)
                .clip(RoundedCornerShape(16.dp))
                .background(MaterialTheme.colorScheme.surfaceContainerLowest)
                .border(1.dp, MaterialTheme.colorScheme.outlineVariant, RoundedCornerShape(16.dp)),
        ) {
            val lut = remember(points) { CurveSpline.evaluateLut(points, 128) }
            val sdrWhiteX = ToneMappingPresets.SDR_WHITE_X

            Canvas(
                modifier = Modifier
                    .fillMaxSize()
                    .pointerInput(Unit) {
                        detectTapGestures(
                            onDoubleTap = { pos ->
                                val w = size.width.coerceAtLeast(1).toFloat()
                                val h = size.height.coerceAtLeast(1).toFloat()
                                val tol = 22.dp.toPx()
                                val pts = latestPoints
                                val hitIdx = pts.indexOfFirst { pt ->
                                    (pos - Offset(pt.x * w, (1f - pt.y) * h)).getDistance() <= tol
                                }
                                if (hitIdx > 0 && hitIdx < pts.lastIndex && pts.size > 2) {
                                    val mutable = pts.toMutableList()
                                    mutable.removeAt(hitIdx)
                                    onPointsChange(mutable)
                                    onPointsCommit()
                                }
                            },
                            onTap = { pos ->
                                val w = size.width.coerceAtLeast(1).toFloat()
                                val h = size.height.coerceAtLeast(1).toFloat()
                                val x = (pos.x / w).coerceIn(0.02f, 0.98f)
                                val y = (1f - pos.y / h).coerceIn(0f, 1f)
                                val pts = latestPoints
                                val near = pts.any { abs(it.x - x) < 0.04f }
                                if (!near && pts.size < 16) {
                                    onPointsChange(CurveSpline.sanitizePoints(pts + CurvePoint(x, y)))
                                    onPointsCommit()
                                }
                            },
                        )
                    }
                    .pointerInput(Unit) {
                        detectDragGestures(
                            onDragStart = { start ->
                                val w = size.width.coerceAtLeast(1).toFloat()
                                val h = size.height.coerceAtLeast(1).toFloat()
                                val tol = 28.dp.toPx()
                                val pts = latestPoints
                                var best = -1
                                var bestDist = tol
                                pts.forEachIndexed { idx, pt ->
                                    val d = (start - Offset(pt.x * w, (1f - pt.y) * h)).getDistance()
                                    if (d < bestDist) {
                                        bestDist = d
                                        best = idx
                                    }
                                }
                                if (best == -1 && pts.size < 16) {
                                    val nx = (start.x / w).coerceIn(0.02f, 0.98f)
                                    val ny = (1f - start.y / h).coerceIn(0f, 1f)
                                    val updated = CurveSpline.sanitizePoints(pts + CurvePoint(nx, ny))
                                    onPointsChange(updated)
                                    best = updated.indexOfFirst { abs(it.x - nx) < 0.02f }
                                }
                                dragIndex = best
                            },
                            onDragEnd = {
                                if (dragIndex >= 0) {
                                    dragIndex = -1
                                    onPointsCommit()
                                }
                            },
                            onDragCancel = { dragIndex = -1 },
                            onDrag = { change, _ ->
                                val idx = dragIndex
                                val pts = latestPoints
                                if (idx < 0 || idx >= pts.size) return@detectDragGestures
                                change.consume()
                                val w = size.width.coerceAtLeast(1).toFloat()
                                val h = size.height.coerceAtLeast(1).toFloat()
                                val rawX = (change.position.x / w).coerceIn(0f, 1f)
                                val rawY = (1f - change.position.y / h).coerceIn(0f, 1f)
                                val clampedX = when (idx) {
                                    0 -> 0f
                                    pts.lastIndex -> 1f
                                    else -> rawX.coerceIn(pts[idx - 1].x + 0.02f, pts[idx + 1].x - 0.02f)
                                }
                                val mutable = pts.toMutableList()
                                mutable[idx] = CurvePoint(clampedX, rawY)
                                onPointsChange(mutable)
                            },
                        )
                    },
            ) {
                val w = size.width
                val h = size.height
                for (i in 1..3) {
                    val gy = h * i / 4f
                    drawLine(Color(0x22FFFFFF), Offset(0f, gy), Offset(w, gy), 1.dp.toPx())
                }

                // Vertical SDR 1.0 diffuse white marker
                val sdrX = sdrWhiteX * w
                drawLine(
                    color = StudioColors.HdrCyan.copy(alpha = 0.65f),
                    start = Offset(sdrX, 0f),
                    end = Offset(sdrX, h),
                    strokeWidth = 1.2.dp.toPx(),
                    pathEffect = PathEffect.dashPathEffect(floatArrayOf(8f, 6f)),
                )

                val curvePath = Path().apply {
                    for (i in lut.indices) {
                        val x = (i / (lut.size - 1f)) * w
                        val y = (1f - lut[i]) * h
                        if (i == 0) moveTo(x, y) else lineTo(x, y)
                    }
                }
                drawPath(curvePath, color = StudioColors.Accent, style = Stroke(width = 2.2.dp.toPx()))

                points.forEach { pt ->
                    val cx = pt.x * w
                    val cy = (1f - pt.y) * h
                    drawCircle(color = Color.White, radius = 6.dp.toPx(), center = Offset(cx, cy))
                    drawCircle(color = StudioColors.Accent, radius = 3.5.dp.toPx(), center = Offset(cx, cy))
                }
            }
        }

        Spacer(Modifier.height(4.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Text("0 (暗部)", style = MaterialTheme.typography.labelSmall)
            Text("SDR 1.0 白点", style = MaterialTheme.typography.labelSmall, color = StudioColors.HdrCyan)
            Text("HDR 6.0x (高光)", style = MaterialTheme.typography.labelSmall)
        }
    }
}
