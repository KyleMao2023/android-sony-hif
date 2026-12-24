package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.math.CurveSpline
import com.sonyheif.editor.model.CurveChannels
import com.sonyheif.editor.model.CurvePoint
import com.sonyheif.editor.ui.theme.StudioColors

private enum class CurveChannelTab(val label: String, val color: Color) {
    MASTER("RGB", Color.White),
    RED("红", Color(0xFFFF5A5A)),
    GREEN("绿", Color(0xFF4ADE80)),
    BLUE("蓝", Color(0xFF38BDF8)),
}

@Composable
fun CurveEditorPanel(
    curves: CurveChannels,
    onCurvesChange: (CurveChannels) -> Unit,
    onCurvesCommit: () -> Unit,
) {
    var selectedTab by remember { mutableStateOf(CurveChannelTab.MASTER) }
    val activePoints = when (selectedTab) {
        CurveChannelTab.MASTER -> curves.master
        CurveChannelTab.RED -> curves.red
        CurveChannelTab.GREEN -> curves.green
        CurveChannelTab.BLUE -> curves.blue
    }
    val latestPoints by rememberUpdatedState(activePoints)
    val latestCurves by rememberUpdatedState(curves)
    var dragIndex by remember { mutableIntStateOf(-1) }

    fun updateChannel(newPts: List<CurvePoint>) {
        val updated = when (selectedTab) {
            CurveChannelTab.MASTER -> latestCurves.copy(master = newPts)
            CurveChannelTab.RED -> latestCurves.copy(red = newPts)
            CurveChannelTab.GREEN -> latestCurves.copy(green = newPts)
            CurveChannelTab.BLUE -> latestCurves.copy(blue = newPts)
        }
        onCurvesChange(updated)
    }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 6.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                val colors = MaterialTheme.colorScheme
                CurveChannelTab.entries.forEach { tab ->
                    val isSel = tab == selectedTab
                    Box(
                        modifier = Modifier
                            .clip(CircleShape)
                            .background(if (isSel) tab.color.copy(alpha = 0.22f) else colors.surfaceContainerHigh)
                            .border(
                                1.dp,
                                if (isSel) tab.color else colors.outlineVariant,
                                CircleShape,
                            )
                            .clickable { selectedTab = tab }
                            .padding(horizontal = 13.dp, vertical = 5.dp),
                    ) {
                        Text(
                            text = tab.label,
                            style = MaterialTheme.typography.labelMedium,
                            color = if (isSel) tab.color else colors.onSurfaceVariant,
                        )
                    }
                }
            }

            TextButton(
                onClick = {
                    updateChannel(CurveChannels.defaultCurve())
                    onCurvesCommit()
                },
            ) {
                Text("重置通道", style = MaterialTheme.typography.labelMedium, color = MaterialTheme.colorScheme.primary)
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
            val lut = remember(activePoints) { CurveSpline.evaluateLut(activePoints, 128) }

            Canvas(
                modifier = Modifier
                    .fillMaxSize()
                    .pointerInput(selectedTab) {
                        detectTapGestures(
                            onDoubleTap = { pos ->
                                val w = size.width.coerceAtLeast(1).toFloat()
                                val h = size.height.coerceAtLeast(1).toFloat()
                                val tol = 22.dp.toPx()
                                val pts = latestPoints
                                val hitIdx = pts.indexOfFirst { pt ->
                                    val px = pt.x * w
                                    val py = (1f - pt.y) * h
                                    (pos - Offset(px, py)).getDistance() <= tol
                                }
                                if (hitIdx > 0 && hitIdx < pts.lastIndex && pts.size > 2) {
                                    val mutable = pts.toMutableList()
                                    mutable.removeAt(hitIdx)
                                    updateChannel(mutable)
                                    onCurvesCommit()
                                }
                            },
                            onTap = { pos ->
                                val w = size.width.coerceAtLeast(1).toFloat()
                                val h = size.height.coerceAtLeast(1).toFloat()
                                val x = (pos.x / w).coerceIn(0.02f, 0.98f)
                                val y = (1f - pos.y / h).coerceIn(0f, 1f)
                                val pts = latestPoints
                                val near = pts.any { kotlin.math.abs(it.x - x) < 0.04f }
                                if (!near && pts.size < 16) {
                                    val updated = CurveSpline.sanitizePoints(pts + CurvePoint(x, y))
                                    updateChannel(updated)
                                    onCurvesCommit()
                                }
                            },
                        )
                    }
                    .pointerInput(selectedTab) {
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
                                    updateChannel(updated)
                                    best = updated.indexOfFirst { kotlin.math.abs(it.x - nx) < 0.02f }
                                }
                                dragIndex = best
                            },
                            onDragEnd = {
                                if (dragIndex >= 0) {
                                    dragIndex = -1
                                    onCurvesCommit()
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
                                val minX = if (idx == 0) 0f else (pts[idx - 1].x + 0.02f)
                                val maxX = if (idx == pts.lastIndex) 1f else (pts[idx + 1].x - 0.02f)
                                val clampedX = if (idx == 0 || idx == pts.lastIndex) {
                                    rawX.coerceIn(0f, 1f).let { if (idx == 0) it.coerceAtMost(maxX) else it.coerceAtLeast(minX) }
                                } else {
                                    rawX.coerceIn(minX, maxX)
                                }
                                val mutable = pts.toMutableList()
                                mutable[idx] = CurvePoint(clampedX, rawY)
                                updateChannel(mutable)
                            },
                        )
                    },
            ) {
                val w = size.width
                val h = size.height
                // 4x4 subtle darkroom grid + diagonal reference
                for (i in 1..3) {
                    val gx = w * i / 4f
                    val gy = h * i / 4f
                    drawLine(Color(0x22FFFFFF), Offset(gx, 0f), Offset(gx, h), 1.dp.toPx())
                    drawLine(Color(0x22FFFFFF), Offset(0f, gy), Offset(w, gy), 1.dp.toPx())
                }
                drawLine(Color(0x30FFFFFF), Offset(0f, h), Offset(w, 0f), 1.dp.toPx())

                val curvePath = Path().apply {
                    for (i in lut.indices) {
                        val x = (i / (lut.size - 1f)) * w
                        val y = (1f - lut[i]) * h
                        if (i == 0) moveTo(x, y) else lineTo(x, y)
                    }
                }
                drawPath(curvePath, color = selectedTab.color, style = Stroke(width = 2.2.dp.toPx()))

                activePoints.forEach { pt ->
                    val cx = pt.x * w
                    val cy = (1f - pt.y) * h
                    drawCircle(color = Color.White, radius = 6.dp.toPx(), center = Offset(cx, cy))
                    drawCircle(color = selectedTab.color, radius = 3.5.dp.toPx(), center = Offset(cx, cy))
                }
            }
        }
        Spacer(Modifier.height(2.dp))
        Text(
            text = "点击添加控制点 · 拖动曲线 · 双击中间点删除",
            style = MaterialTheme.typography.labelSmall,
        )
    }
}
