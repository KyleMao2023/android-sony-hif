package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.model.ExportFormat
import com.sonyheif.editor.model.ExportResolution
import com.sonyheif.editor.ui.theme.StudioColors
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
    var format by remember {
        mutableStateOf(if (isHdrSource) ExportFormat.ULTRA_HDR_JPEG else ExportFormat.SDR_P3_JPEG)
    }
    var resolution by remember { mutableStateOf(ExportResolution.ORIGINAL) }
    var quality by remember { mutableIntStateOf(95) }

    ModalBottomSheet(
        onDismissRequest = { if (!exportState.isExporting) onDismiss() },
        containerColor = StudioColors.Surface,
        contentColor = StudioColors.TextPrimary,
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 20.dp)
                .padding(bottom = 28.dp),
        ) {
            Text("导出新副本", style = MaterialTheme.typography.titleLarge)
            Spacer(Modifier.height(4.dp))
            Text(
                text = "保存至 Pictures/SonyHeifEditor，绝不覆盖原始相机文件",
                style = MaterialTheme.typography.bodyMedium,
            )

            Spacer(Modifier.height(16.dp))
            Text("格式", style = MaterialTheme.typography.labelMedium)
            Spacer(Modifier.height(6.dp))

            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                ExportFormat.entries.forEach { f ->
                    val enabled = (f != ExportFormat.ULTRA_HDR_JPEG) || isHdrSource
                    val active = format == f
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (active) StudioColors.Accent.copy(alpha = 0.16f) else StudioColors.SurfaceElevated)
                            .border(
                                1.dp,
                                if (active) StudioColors.Accent else StudioColors.CardBorder,
                                RoundedCornerShape(10.dp),
                            )
                            .clickable(enabled = enabled && !exportState.isExporting) { format = f }
                            .padding(10.dp),
                    ) {
                        Text(
                            text = if (!enabled) "${f.label}（仅 HDR 源图可用）" else f.label,
                            style = MaterialTheme.typography.titleMedium,
                            color = when {
                                !enabled -> StudioColors.TextSecondary.copy(alpha = 0.45f)
                                active -> StudioColors.Accent
                                else -> StudioColors.TextPrimary
                            },
                        )
                        Text(text = f.subtitle, style = MaterialTheme.typography.labelSmall)
                    }
                }
            }

            Spacer(Modifier.height(14.dp))
            Text("分辨率", style = MaterialTheme.typography.labelMedium)
            Spacer(Modifier.height(6.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                ExportResolution.entries.forEach { res ->
                    val active = resolution == res
                    Box(
                        modifier = Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (active) StudioColors.Accent else StudioColors.SurfaceElevated)
                            .clickable(enabled = !exportState.isExporting) { resolution = res }
                            .padding(vertical = 10.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        Text(
                            text = res.label,
                            style = MaterialTheme.typography.labelMedium,
                            color = if (active) Color.White else StudioColors.TextSecondary,
                        )
                    }
                }
            }

            Spacer(Modifier.height(14.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Text("JPEG 质量", style = MaterialTheme.typography.labelMedium)
                Text("$quality%", style = MaterialTheme.typography.labelMedium, color = StudioColors.Accent)
            }
            Slider(
                value = quality.toFloat(),
                onValueChange = { if (!exportState.isExporting) quality = it.roundToInt() },
                valueRange = 75f..100f,
                colors = SliderDefaults.colors(thumbColor = Color.White, activeTrackColor = StudioColors.Accent),
            )

            Spacer(Modifier.height(10.dp))

            when {
                exportState.isExporting -> {
                    Text(
                        text = "正在分块高精度渲染 ${(exportState.progress * 100).roundToInt()}%...",
                        style = MaterialTheme.typography.bodyMedium,
                    )
                    Spacer(Modifier.height(8.dp))
                    LinearProgressIndicator(
                        progress = { exportState.progress },
                        modifier = Modifier.fillMaxWidth(),
                        color = StudioColors.Accent,
                        trackColor = StudioColors.SurfaceElevated,
                    )
                }
                exportState.exportedUri != null -> {
                    Text(
                        text = "已保存: ${exportState.exportedFileName}" +
                            if (exportState.exportedHasGainmap) " · 含 Ultra HDR Gainmap" else "",
                        style = MaterialTheme.typography.bodyMedium,
                        color = StudioColors.SuccessGreen,
                    )
                    Spacer(Modifier.height(12.dp))
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        OutlinedButton(
                            onClick = onViewExported,
                            modifier = Modifier.weight(1f),
                        ) {
                            Text("在相册查看")
                        }
                        Button(
                            onClick = onShareExported,
                            modifier = Modifier.weight(1f),
                            colors = ButtonDefaults.buttonColors(containerColor = StudioColors.Accent),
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
                            color = StudioColors.DangerRed,
                        )
                        Spacer(Modifier.height(8.dp))
                    }
                    Button(
                        onClick = { onExport(format, resolution, quality) },
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(50.dp),
                        shape = RoundedCornerShape(12.dp),
                        colors = ButtonDefaults.buttonColors(containerColor = StudioColors.Accent),
                    ) {
                        Text("开始导出")
                    }
                }
            }
        }
    }
}
