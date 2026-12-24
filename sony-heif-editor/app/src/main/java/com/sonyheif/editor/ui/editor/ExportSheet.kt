package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.SegmentedButton
import androidx.compose.material3.SegmentedButtonDefaults
import androidx.compose.material3.SingleChoiceSegmentedButtonRow
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.model.ExportFormat
import com.sonyheif.editor.model.ExportResolution
import kotlin.math.roundToInt

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun ExportSheet(
    isHdrSource: Boolean,
    exportState: ExportState,
    onExport: (ExportFormat, ExportResolution, Int) -> Unit,
    onShareExported: () -> Unit,
    onViewExported: () -> Unit,
    onDismiss: () -> Unit,
) {
    val colors = MaterialTheme.colorScheme
    var format by remember {
        mutableStateOf(if (isHdrSource) ExportFormat.ULTRA_HDR_JPEG else ExportFormat.SDR_P3_JPEG)
    }
    var resolution by remember { mutableStateOf(ExportResolution.ORIGINAL) }
    var quality by remember { mutableIntStateOf(95) }

    ModalBottomSheet(
        onDismissRequest = { if (!exportState.isExporting) onDismiss() },
        containerColor = colors.surfaceContainerLow,
        contentColor = colors.onSurface,
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 20.dp)
                .padding(bottom = 28.dp),
        ) {
            Text("导出新副本", style = MaterialTheme.typography.titleLarge, color = colors.onSurface)
            Spacer(Modifier.height(4.dp))
            Text(
                text = "保存至 Pictures/SonyHeifEditor，绝不覆盖原始相机文件",
                style = MaterialTheme.typography.bodyMedium,
                color = colors.onSurfaceVariant,
            )

            Spacer(Modifier.height(16.dp))
            Text("格式", style = MaterialTheme.typography.labelMedium, color = colors.onSurface)
            Spacer(Modifier.height(8.dp))

            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                ExportFormat.entries.forEach { f ->
                    val enabled = (f != ExportFormat.ULTRA_HDR_JPEG) || isHdrSource
                    val active = format == f
                    Surface(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(16.dp))
                            .clickable(enabled = enabled && !exportState.isExporting) { format = f },
                        shape = RoundedCornerShape(16.dp),
                        color = if (active) colors.primaryContainer else colors.surfaceContainer,
                        border = BorderStroke(
                            1.dp,
                            if (active) colors.primary else colors.outlineVariant,
                        ),
                    ) {
                        Column(modifier = Modifier.padding(12.dp)) {
                            Text(
                                text = if (!enabled) "${f.label}（仅 HDR 源图可用）" else f.label,
                                style = MaterialTheme.typography.titleSmall,
                                color = when {
                                    !enabled -> colors.onSurfaceVariant.copy(alpha = 0.45f)
                                    active -> colors.onPrimaryContainer
                                    else -> colors.onSurface
                                },
                            )
                            Spacer(Modifier.height(2.dp))
                            Text(
                                text = f.subtitle,
                                style = MaterialTheme.typography.labelSmall,
                                color = if (active) colors.onPrimaryContainer.copy(alpha = 0.8f) else colors.onSurfaceVariant,
                            )
                        }
                    }
                }
            }

            Spacer(Modifier.height(14.dp))
            Text("分辨率", style = MaterialTheme.typography.labelMedium, color = colors.onSurface)
            Spacer(Modifier.height(8.dp))

            SingleChoiceSegmentedButtonRow(modifier = Modifier.fillMaxWidth()) {
                val entries = ExportResolution.entries
                entries.forEachIndexed { index, res ->
                    SegmentedButton(
                        selected = resolution == res,
                        onClick = { if (!exportState.isExporting) resolution = res },
                        enabled = !exportState.isExporting,
                        shape = SegmentedButtonDefaults.itemShape(index = index, count = entries.size),
                        colors = SegmentedButtonDefaults.colors(
                            activeContainerColor = colors.primaryContainer,
                            activeContentColor = colors.onPrimaryContainer,
                            inactiveContainerColor = colors.surfaceContainer,
                            inactiveContentColor = colors.onSurfaceVariant,
                            activeBorderColor = colors.primary,
                            inactiveBorderColor = colors.outlineVariant,
                        ),
                        label = {
                            Text(
                                text = res.label,
                                style = MaterialTheme.typography.labelMedium,
                                maxLines = 1,
                            )
                        },
                    )
                }
            }

            Spacer(Modifier.height(10.dp))

            PrecisionSlider(
                label = "JPEG 质量",
                value = quality.toFloat(),
                valueRange = 75f..100f,
                defaultValue = 95f,
                formatValue = { "${it.roundToInt()}%" },
                onValueChange = { if (!exportState.isExporting) quality = it.roundToInt() },
                onValueChangeFinished = {},
                modifier = Modifier.padding(horizontal = 0.dp),
            )

            Spacer(Modifier.height(12.dp))

            when {
                exportState.isExporting -> {
                    Text(
                        text = "正在分块高精度渲染 ${(exportState.progress * 100).roundToInt()}%...",
                        style = MaterialTheme.typography.bodyMedium,
                        color = colors.onSurface,
                    )
                    Spacer(Modifier.height(8.dp))
                    LinearProgressIndicator(
                        progress = { exportState.progress },
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(CircleShape),
                        color = colors.primary,
                        trackColor = colors.surfaceContainerHighest,
                    )
                }
                exportState.exportedUri != null -> {
                    Text(
                        text = "已保存: ${exportState.exportedFileName}" +
                            if (exportState.exportedHasGainmap) " · 含 Ultra HDR Gainmap" else "",
                        style = MaterialTheme.typography.bodyMedium,
                        color = colors.tertiary,
                    )
                    Spacer(Modifier.height(12.dp))
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        FilledTonalButton(
                            onClick = onViewExported,
                            modifier = Modifier.weight(1f),
                            shape = CircleShape,
                            colors = ButtonDefaults.filledTonalButtonColors(
                                containerColor = colors.surfaceContainerHigh,
                                contentColor = colors.onSurface,
                            ),
                        ) {
                            Text("在相册查看")
                        }
                        Button(
                            onClick = onShareExported,
                            modifier = Modifier.weight(1f),
                            shape = CircleShape,
                            colors = ButtonDefaults.buttonColors(
                                containerColor = colors.primary,
                                contentColor = colors.onPrimary,
                            ),
                        ) {
                            Text("分享")
                        }
                    }
                }
                else -> {
                    if (exportState.error != null) {
                        Text(
                            text = exportState.error,
                            style = MaterialTheme.typography.bodyMedium,
                            color = colors.error,
                        )
                        Spacer(Modifier.height(8.dp))
                    }
                    Button(
                        onClick = { onExport(format, resolution, quality) },
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(52.dp),
                        shape = CircleShape,
                        colors = ButtonDefaults.buttonColors(
                            containerColor = colors.primary,
                            contentColor = colors.onPrimary,
                        ),
                    ) {
                        Text("开始导出", style = MaterialTheme.typography.labelLarge)
                    }
                }
            }
        }
    }
}
