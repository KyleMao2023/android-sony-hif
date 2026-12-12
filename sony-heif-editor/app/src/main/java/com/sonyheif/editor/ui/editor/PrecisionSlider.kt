package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.ui.theme.StudioColors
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
    var lastHapticSide by remember { mutableFloatStateOf(value - defaultValue) }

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
                color = if (abs(value - defaultValue) > 1e-3f) StudioColors.TextPrimary else StudioColors.TextSecondary,
            )
            Text(
                text = formatValue(value),
                style = MaterialTheme.typography.labelMedium,
                color = if (abs(value - defaultValue) > 1e-3f) StudioColors.Accent else StudioColors.TextSecondary,
            )
        }

        val minV = valueRange.start
        val maxV = valueRange.endInclusive
        val span = (maxV - minV).coerceAtLeast(1e-4f)

        Canvas(
            modifier = Modifier
                .fillMaxWidth()
                .height(34.dp)
                .pointerInput(minV, maxV, defaultValue) {
                    detectTapGestures(
                        onDoubleTap = {
                            haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                            onValueChange(defaultValue)
                            onValueChangeFinished()
                        },
                        onTap = { pos ->
                            val frac = (pos.x / size.width.coerceAtLeast(1)).coerceIn(0f, 1f)
                            var target = minV + frac * span
                            if (abs(target - defaultValue) < span * 0.025f) {
                                target = defaultValue
                            }
                            onValueChange(target)
                            onValueChangeFinished()
                        },
                    )
                }
                .pointerInput(minV, maxV, defaultValue) {
                    detectHorizontalDragGestures(
                        onDragEnd = { onValueChangeFinished() },
                        onDragCancel = { onValueChangeFinished() },
                        onHorizontalDrag = { change, dragAmount ->
                            change.consume()
                            val delta = (dragAmount / size.width.coerceAtLeast(1)) * span
                            var next = (latestVal + delta).coerceIn(minV, maxV)
                            val diff = next - defaultValue
                            if ((lastHapticSide < 0f && diff >= 0f) || (lastHapticSide > 0f && diff <= 0f)) {
                                haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                            }
                            if (abs(diff) < span * 0.015f) {
                                next = defaultValue
                            }
                            lastHapticSide = next - defaultValue
                            onValueChange(next)
                        },
                    )
                },
        ) {
            val cy = size.height * 0.5f
            val w = size.width
            val pad = 8.dp.toPx()
            val trackW = (w - pad * 2f).coerceAtLeast(1f)
            val frac = ((value - minV) / span).coerceIn(0f, 1f)
            val defFrac = ((defaultValue - minV) / span).coerceIn(0f, 1f)

            val defX = pad + defFrac * trackW
            val curX = pad + frac * trackW

            // Subtle ruler ticks
            val tickCount = 24
            for (i in 0..tickCount) {
                val tx = pad + (i / tickCount.toFloat()) * trackW
                val isCenter = i == tickCount / 2
                drawLine(
                    color = if (isCenter) Color(0x66FFFFFF) else Color(0x28FFFFFF),
                    start = Offset(tx, cy - if (isCenter) 6.dp.toPx() else 3.dp.toPx()),
                    end = Offset(tx, cy + if (isCenter) 6.dp.toPx() else 3.dp.toPx()),
                    strokeWidth = 1.dp.toPx(),
                )
            }

            // Track base
            drawLine(
                color = StudioColors.CardBorder,
                start = Offset(pad, cy),
                end = Offset(pad + trackW, cy),
                strokeWidth = 3.dp.toPx(),
            )

            // Active fill from defaultValue to current
            drawLine(
                color = StudioColors.Accent,
                start = Offset(defX, cy),
                end = Offset(curX, cy),
                strokeWidth = 3.dp.toPx(),
            )

            // Thumb
            drawCircle(
                color = Color.White,
                radius = 7.dp.toPx(),
                center = Offset(curX, cy),
            )
            drawCircle(
                color = StudioColors.Accent,
                radius = 3.5.dp.toPx(),
                center = Offset(curX, cy),
            )
        }
    }
}
