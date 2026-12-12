package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathOperation
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.ui.theme.StudioColors
import kotlin.math.abs

private enum class DragHandle {
    NONE, TOP_LEFT, TOP_RIGHT, BOTTOM_LEFT, BOTTOM_RIGHT, MOVE
}

@Composable
fun CropOverlay(
    srcWidth: Int,
    srcHeight: Int,
    rotQuarter: Int,
    cropLeft: Float,
    cropTop: Float,
    cropRight: Float,
    cropBottom: Float,
    aspectRatioLock: Float?,
    onCropChange: (Float, Float, Float, Float) -> Unit,
    onCropCommit: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val rotW = if (rotQuarter and 1 != 0) srcHeight else srcWidth
    val rotH = if (rotQuarter and 1 != 0) srcWidth else srcHeight
    val rotAspect = rotW.toFloat() / rotH.coerceAtLeast(1).toFloat()

    val curL by rememberUpdatedState(cropLeft)
    val curT by rememberUpdatedState(cropTop)
    val curR by rememberUpdatedState(cropRight)
    val curB by rememberUpdatedState(cropBottom)
    val curLock by rememberUpdatedState(aspectRatioLock)
    var activeHandle by remember { mutableStateOf(DragHandle.NONE) }

    Canvas(
        modifier = modifier
            .fillMaxSize()
            .pointerInput(rotAspect) {
                detectDragGestures(
                    onDragStart = { start ->
                        val box = computeImageBounds(size.width.toFloat(), size.height.toFloat(), rotAspect)
                        val l = box.left + curL * box.width
                        val t = box.top + curT * box.height
                        val r = box.left + curR * box.width
                        val b = box.top + curB * box.height
                        val tol = 34.dp.toPx()

                        activeHandle = when {
                            (start - Offset(l, t)).getDistance() <= tol -> DragHandle.TOP_LEFT
                            (start - Offset(r, t)).getDistance() <= tol -> DragHandle.TOP_RIGHT
                            (start - Offset(l, b)).getDistance() <= tol -> DragHandle.BOTTOM_LEFT
                            (start - Offset(r, b)).getDistance() <= tol -> DragHandle.BOTTOM_RIGHT
                            start.x in l..r && start.y in t..b -> DragHandle.MOVE
                            else -> DragHandle.NONE
                        }
                    },
                    onDragEnd = {
                        if (activeHandle != DragHandle.NONE) {
                            activeHandle = DragHandle.NONE
                            onCropCommit()
                        }
                    },
                    onDragCancel = { activeHandle = DragHandle.NONE },
                    onDrag = { change, dragAmount ->
                        if (activeHandle == DragHandle.NONE) return@detectDragGestures
                        change.consume()
                        val box = computeImageBounds(size.width.toFloat(), size.height.toFloat(), rotAspect)
                        val dx = dragAmount.x / box.width.coerceAtLeast(1f)
                        val dy = dragAmount.y / box.height.coerceAtLeast(1f)
                        val minSpan = 0.08f

                        var l = curL
                        var t = curT
                        var r = curR
                        var b = curB

                        when (activeHandle) {
                            DragHandle.MOVE -> {
                                val w = r - l
                                val h = b - t
                                l = (l + dx).coerceIn(0f, 1f - w)
                                t = (t + dy).coerceIn(0f, 1f - h)
                                r = l + w
                                b = t + h
                            }
                            DragHandle.TOP_LEFT -> {
                                l = (l + dx).coerceIn(0f, r - minSpan)
                                t = (t + dy).coerceIn(0f, b - minSpan)
                            }
                            DragHandle.TOP_RIGHT -> {
                                r = (r + dx).coerceIn(l + minSpan, 1f)
                                t = (t + dy).coerceIn(0f, b - minSpan)
                            }
                            DragHandle.BOTTOM_LEFT -> {
                                l = (l + dx).coerceIn(0f, r - minSpan)
                                b = (b + dy).coerceIn(t + minSpan, 1f)
                            }
                            DragHandle.BOTTOM_RIGHT -> {
                                r = (r + dx).coerceIn(l + minSpan, 1f)
                                b = (b + dy).coerceIn(t + minSpan, 1f)
                            }
                            DragHandle.NONE -> Unit
                        }

                        val lock = curLock
                        if (lock != null && activeHandle != DragHandle.MOVE) {
                            val normRatio = lock / rotAspect
                            val w = r - l
                            var h = (w / normRatio).coerceAtLeast(minSpan)
                            if (activeHandle == DragHandle.TOP_LEFT || activeHandle == DragHandle.TOP_RIGHT) {
                                if (b - h < 0f) {
                                    h = b
                                    val adjW = (h * normRatio).coerceAtLeast(minSpan)
                                    if (activeHandle == DragHandle.TOP_LEFT) l = r - adjW else r = l + adjW
                                }
                                t = (b - h).coerceIn(0f, b - minSpan)
                            } else {
                                if (t + h > 1f) {
                                    h = 1f - t
                                    val adjW = (h * normRatio).coerceAtLeast(minSpan)
                                    if (activeHandle == DragHandle.BOTTOM_LEFT) l = r - adjW else r = l + adjW
                                }
                                b = (t + h).coerceIn(t + minSpan, 1f)
                            }
                        }

                        onCropChange(l, t, r, b)
                    },
                )
            },
    ) {
        val box = computeImageBounds(size.width, size.height, rotAspect)
        val cropRect = Rect(
            left = box.left + cropLeft * box.width,
            top = box.top + cropTop * box.height,
            right = box.left + cropRight * box.width,
            bottom = box.top + cropBottom * box.height,
        )

        // Dim outside crop area
        val outer = Path().apply { addRect(Rect(Offset.Zero, Size(size.width, size.height))) }
        val inner = Path().apply { addRect(cropRect) }
        val mask = Path.combine(PathOperation.Difference, outer, inner)
        drawPath(mask, color = Color(0x99000000))

        // Crop border
        drawRect(
            color = Color.White,
            topLeft = cropRect.topLeft,
            size = cropRect.size,
            style = Stroke(width = 1.5.dp.toPx()),
        )

        // Rule of thirds grid
        val thirdW = cropRect.width / 3f
        val thirdH = cropRect.height / 3f
        val gridColor = Color(0x66FFFFFF)
        val sw = 0.8.dp.toPx()
        for (k in 1..2) {
            drawLine(
                gridColor,
                Offset(cropRect.left + thirdW * k, cropRect.top),
                Offset(cropRect.left + thirdW * k, cropRect.bottom),
                sw,
            )
            drawLine(
                gridColor,
                Offset(cropRect.left, cropRect.top + thirdH * k),
                Offset(cropRect.right, cropRect.top + thirdH * k),
                sw,
            )
        }

        // Corner accent brackets
        val arm = 18.dp.toPx()
        val thick = 3.dp.toPx()
        val corners = listOf(
            cropRect.topLeft to Pair(Offset(arm, 0f), Offset(0f, arm)),
            cropRect.topRight to Pair(Offset(-arm, 0f), Offset(0f, arm)),
            cropRect.bottomLeft to Pair(Offset(arm, 0f), Offset(0f, -arm)),
            cropRect.bottomRight to Pair(Offset(-arm, 0f), Offset(0f, -arm)),
        )
        for ((pt, dirs) in corners) {
            drawLine(StudioColors.Accent, pt, pt + dirs.first, thick)
            drawLine(StudioColors.Accent, pt, pt + dirs.second, thick)
        }
    }
}

private fun computeImageBounds(viewW: Float, viewH: Float, imgAspect: Float): Rect {
    val viewAspect = viewW / viewH.coerceAtLeast(1f)
    val w: Float
    val h: Float
    if (imgAspect > viewAspect) {
        w = viewW
        h = viewW / imgAspect.coerceAtLeast(1e-4f)
    } else {
        h = viewH
        w = viewH * imgAspect
    }
    val l = (viewW - w) * 0.5f
    val t = (viewH - h) * 0.5f
    return Rect(l, t, l + w, t + h)
}

fun fitCropToAspect(
    srcWidth: Int,
    srcHeight: Int,
    rotQuarter: Int,
    targetAspect: Float,
): FloatArray {
    val rotW = if (rotQuarter and 1 != 0) srcHeight else srcWidth
    val rotH = if (rotQuarter and 1 != 0) srcWidth else srcHeight
    val rotAspect = rotW.toFloat() / rotH.coerceAtLeast(1).toFloat()
    val normRatio = targetAspect / rotAspect
    val w: Float
    val h: Float
    if (normRatio >= 1f) {
        w = 1f
        h = (1f / normRatio).coerceIn(0.1f, 1f)
    } else {
        h = 1f
        w = normRatio.coerceIn(0.1f, 1f)
    }
    val l = (1f - w) * 0.5f
    val t = (1f - h) * 0.5f
    return floatArrayOf(l, t, l + w, t + h)
}
