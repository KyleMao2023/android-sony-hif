package com.sonyheif.editor.ui.editor

import androidx.compose.animation.core.animateDpAsState
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.unit.dp
import java.util.Locale
import kotlin.math.abs

@Composable
fun PrecisionSlider(
    label: String,
    value: Float,
    valueRange: ClosedFloatingPointRange<Float> = -1f..1f,
    defaultValue: Float = 0f,
    formatValue: (Float) -> String = { v ->
        val pct = v * 100f
        if (abs(pct) < 0.5f) "0" else String.format(Locale.US, "%+.0f", pct)
    },
    onValueChange: (Float) -> Unit,
    onValueChangeFinished: () -> Unit,
    modifier: Modifier = Modifier,
) {
    val haptic = LocalHapticFeedback.current
    val latestVal by rememberUpdatedState(value)
    val latestOnValueChange by rememberUpdatedState(onValueChange)
    val latestOnValueChangeFinished by rememberUpdatedState(onValueChangeFinished)
    var isDragging by remember { mutableStateOf(false) }

    val minV = valueRange.start
    val maxV = valueRange.endInclusive
    val span = (maxV - minV).coerceAtLeast(1e-4f)
    val isModified = abs(value - defaultValue) > span * 0.002f

    val colors = MaterialTheme.colorScheme
    val handleWidth by animateDpAsState(
        targetValue = if (isDragging) 6.dp else 4.dp,
        label = "sliderHandleWidth",
    )
    val handleHeight by animateDpAsState(
        targetValue = if (isDragging) 28.dp else 24.dp,
        label = "sliderHandleHeight",
    )

    Column(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 16.dp, vertical = 4.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                text = label,
                style = MaterialTheme.typography.labelMedium,
                color = if (isModified) colors.onSurface else colors.onSurfaceVariant,
            )
            Surface(
                shape = CircleShape,
                color = if (isModified) colors.primaryContainer else colors.surfaceContainerHigh,
                modifier = Modifier
                    .clip(CircleShape)
                    .clickable(enabled = isModified) {
                        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                        latestOnValueChange(defaultValue)
                        latestOnValueChangeFinished()
                    },
            ) {
                Text(
                    text = formatValue(value),
                    style = MaterialTheme.typography.labelMedium,
                    color = if (isModified) colors.onPrimaryContainer else colors.onSurfaceVariant,
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 3.dp),
                )
            }
        }

        Canvas(
            modifier = Modifier
                .fillMaxWidth()
                .height(48.dp)
                .pointerInput(minV, maxV, defaultValue) {
                    val pad = 12.dp.toPx()
                    val thumbGrabRadius = 32.dp.toPx()
                    awaitEachGesture {
                        val down = awaitFirstDown(requireUnconsumed = false)
                        val trackW = (size.width - pad * 2f).coerceAtLeast(1f)
                        val currentFrac = ((latestVal - minV) / span).coerceIn(0f, 1f)
                        val thumbX = pad + currentFrac * trackW

                        var dragging = abs(down.position.x - thumbX) <= thumbGrabRadius
                        if (dragging) {
                            isDragging = true
                            down.consume()
                        }

                        var rawVal = latestVal
                        var lastHapticSide = latestVal - defaultValue
                        var totalDx = 0f
                        var totalDy = 0f
                        var moved = false
                        var yieldedToScroll = false
                        val slop = viewConfiguration.touchSlop * 0.55f

                        try {
                            while (true) {
                                val event = awaitPointerEvent()
                                val change = event.changes.firstOrNull { it.id == down.id } ?: break
                                if (!change.pressed) break

                                val dx = change.position.x - change.previousPosition.x
                                val dy = change.position.y - change.previousPosition.y
                                totalDx += dx
                                totalDy += dy

                                if (!dragging) {
                                    if (abs(totalDy) > slop && abs(totalDy) > abs(totalDx) * 1.4f) {
                                        yieldedToScroll = true
                                        break
                                    }
                                    if (abs(totalDx) > slop || (abs(totalDx) > 4f && abs(totalDx) >= abs(totalDy) * 0.55f)) {
                                        dragging = true
                                        isDragging = true
                                    }
                                }

                                if (dragging && abs(dx) > 0f) {
                                    change.consume()
                                    moved = true
                                    rawVal = (rawVal + (dx / trackW) * span).coerceIn(minV, maxV)
                                    val diff = rawVal - defaultValue
                                    if ((lastHapticSide < 0f && diff >= 0f) || (lastHapticSide > 0f && diff <= 0f)) {
                                        haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                    }
                                    val snapped = if (abs(diff) < span * 0.012f) defaultValue else rawVal
                                    lastHapticSide = snapped - defaultValue
                                    latestOnValueChange(snapped)
                                }
                            }
                        } finally {
                            isDragging = false
                        }

                        if (dragging && moved) {
                            latestOnValueChangeFinished()
                        } else if (!yieldedToScroll && !moved) {
                            val frac = ((down.position.x - pad) / trackW).coerceIn(0f, 1f)
                            var target = (minV + frac * span).coerceIn(minV, maxV)
                            if (abs(target - defaultValue) < span * 0.02f) {
                                target = defaultValue
                            }
                            haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                            latestOnValueChange(target)
                            latestOnValueChangeFinished()
                        }
                    }
                },
        ) {
            val cy = size.height * 0.5f
            val pad = 12.dp.toPx()
            val trackW = (size.width - pad * 2f).coerceAtLeast(1f)
            val frac = ((value - minV) / span).coerceIn(0f, 1f)
            val defFrac = ((defaultValue - minV) / span).coerceIn(0f, 1f)

            val defX = pad + defFrac * trackW
            val curX = pad + frac * trackW
            val trackStroke = 6.dp.toPx()

            // Inactive track base
            drawLine(
                color = colors.surfaceContainerHighest,
                start = Offset(pad, cy),
                end = Offset(pad + trackW, cy),
                strokeWidth = trackStroke,
                cap = StrokeCap.Round,
            )

            // Active segment from defaultValue to current
            if (abs(curX - defX) > 1f) {
                drawLine(
                    color = colors.primary,
                    start = Offset(defX, cy),
                    end = Offset(curX, cy),
                    strokeWidth = trackStroke,
                    cap = StrokeCap.Round,
                )
            }

            // End stop dots
            val stopRadius = 2.dp.toPx()
            drawCircle(
                color = colors.onSurfaceVariant.copy(alpha = 0.45f),
                radius = stopRadius,
                center = Offset(pad + 3.dp.toPx(), cy),
            )
            drawCircle(
                color = colors.onSurfaceVariant.copy(alpha = 0.45f),
                radius = stopRadius,
                center = Offset(pad + trackW - 3.dp.toPx(), cy),
            )

            // Subtle default-value dot
            if (abs(curX - defX) > 10.dp.toPx()) {
                drawCircle(
                    color = colors.onSurfaceVariant.copy(alpha = 0.7f),
                    radius = 2.5.dp.toPx(),
                    center = Offset(defX, cy),
                )
            }

            // M3 expressive vertical pill handle with surfaceContainerLow halo
            val hw = handleWidth.toPx()
            val hh = handleHeight.toPx()
            val gap = 4.dp.toPx()
            drawRoundRect(
                color = colors.surfaceContainerLow,
                topLeft = Offset(curX - hw * 0.5f - gap, cy - hh * 0.5f - gap * 0.5f),
                size = Size(hw + gap * 2f, hh + gap),
                cornerRadius = CornerRadius((hw + gap * 2f) * 0.5f),
            )
            drawRoundRect(
                color = colors.primary,
                topLeft = Offset(curX - hw * 0.5f, cy - hh * 0.5f),
                size = Size(hw, hh),
                cornerRadius = CornerRadius(hw * 0.5f),
            )
        }
    }
}
