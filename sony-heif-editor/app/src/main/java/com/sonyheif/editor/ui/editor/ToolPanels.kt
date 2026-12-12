package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.FileOpen
import androidx.compose.material.icons.rounded.Flip
import androidx.compose.material.icons.rounded.RotateRight
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.model.AspectRatioPreset
import com.sonyheif.editor.model.EditParams
import com.sonyheif.editor.model.HslAdjustment
import com.sonyheif.editor.model.PhotoMetadata
import com.sonyheif.editor.model.ToneMappingMode
import com.sonyheif.editor.ui.theme.StudioColors
import java.util.Locale

private val HSL_BAND_COLORS = listOf(
    "红" to Color(0xFFEF4444),
    "橙" to Color(0xFFF97316),
    "黄" to Color(0xFFEAB308),
    "绿" to Color(0xFF22C55E),
    "青" to Color(0xFF06B6D4),
    "蓝" to Color(0xFF3B82F6),
    "紫" to Color(0xFFA855F7),
    "品" to Color(0xFFEC4899),
)

@Composable
fun EditorToolBarAndPanel(
    state: EditorUiState,
    selectedAspect: AspectRatioPreset,
    onSelectAspect: (AspectRatioPreset) -> Unit,
    onPickCubeLut: () -> Unit,
    viewModel: EditorViewModel,
) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .background(StudioColors.Surface)
            .border(1.dp, StudioColors.CardBorder),
    ) {
        // Active panel content
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .height(210.dp),
        ) {
            when (state.activeTab) {
                EditorTab.CROP -> CropPanel(
                    params = state.params,
                    meta = state.metadata,
                    selectedAspect = selectedAspect,
                    onSelectAspect = onSelectAspect,
                    viewModel = viewModel,
                )
                EditorTab.LIGHT -> LightPanel(state.params, viewModel)
                EditorTab.COLOR -> ColorPanel(state.params, viewModel)
                EditorTab.CURVE -> CurveEditorPanel(
                    curves = state.params.curves,
                    onCurvesChange = { nextCurves ->
                        viewModel.updateParamsLive { it.copy(curves = nextCurves) }
                    },
                    onCurvesCommit = { viewModel.commitHistoryStep("调整曲线") },
                )
                EditorTab.HSL -> HslPanel(
                    params = state.params,
                    selectedBand = state.selectedHslBand,
                    onSelectBand = viewModel::setSelectedHslBand,
                    viewModel = viewModel,
                )
                EditorTab.RENDER -> RenderPanel(
                    state = state,
                    onPickCubeLut = onPickCubeLut,
                    viewModel = viewModel,
                )
            }
        }

        // Bottom tab bar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(Color(0xFF0E1015))
                .padding(horizontal = 8.dp, vertical = 8.dp),
            horizontalArrangement = Arrangement.SpaceEvenly,
        ) {
            EditorTab.entries.forEach { tab ->
                val selected = tab == state.activeTab
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(10.dp))
                        .background(if (selected) StudioColors.Accent.copy(alpha = 0.18f) else Color.Transparent)
                        .clickable { viewModel.setActiveTab(tab) }
                        .padding(horizontal = 12.dp, vertical = 7.dp),
                ) {
                    Text(
                        text = tab.label,
                        style = MaterialTheme.typography.labelMedium,
                        color = if (selected) StudioColors.Accent else StudioColors.TextSecondary,
                    )
                }
            }
        }
    }
}

@Composable
private fun CropPanel(
    params: EditParams,
    meta: PhotoMetadata?,
    selectedAspect: AspectRatioPreset,
    onSelectAspect: (AspectRatioPreset) -> Unit,
    viewModel: EditorViewModel,
) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState())
            .padding(vertical = 8.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState())
                .padding(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            AspectRatioPreset.entries.forEach { preset ->
                val active = preset == selectedAspect
                Box(
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .background(if (active) StudioColors.Accent else StudioColors.SurfaceElevated)
                        .clickable {
                            onSelectAspect(preset)
                            val m = meta ?: return@clickable
                            val ratio = when (preset) {
                                AspectRatioPreset.FREE -> null
                                AspectRatioPreset.ORIGINAL -> {
                                    val rw = if (params.rotQuarter and 1 != 0) m.height else m.width
                                    val rh = if (params.rotQuarter and 1 != 0) m.width else m.height
                                    rw.toFloat() / rh.coerceAtLeast(1)
                                }
                                else -> preset.ratio
                            }
                            if (ratio == null) {
                                viewModel.updateParamsLive {
                                    it.copy(cropLeft = 0f, cropTop = 0f, cropRight = 1f, cropBottom = 1f)
                                }
                            } else {
                                val box = fitCropToAspect(m.width, m.height, params.rotQuarter, ratio)
                                viewModel.updateParamsLive {
                                    it.copy(
                                        cropLeft = box[0],
                                        cropTop = box[1],
                                        cropRight = box[2],
                                        cropBottom = box[3],
                                    )
                                }
                            }
                            viewModel.commitHistoryStep("裁剪比例: ${preset.label}")
                        }
                        .padding(horizontal = 12.dp, vertical = 6.dp),
                ) {
                    Text(
                        text = preset.label,
                        style = MaterialTheme.typography.labelMedium,
                        color = if (active) Color.White else StudioColors.TextSecondary,
                    )
                }
            }
        }

        Spacer(Modifier.height(8.dp))

        PrecisionSlider(
            label = "水平校正",
            value = params.straightenDeg,
            valueRange = -45f..45f,
            defaultValue = 0f,
            formatValue = { String.format(Locale.US, "%+.1f°", it) },
            onValueChange = { deg -> viewModel.updateParamsLive { it.copy(straightenDeg = deg) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("水平校正") },
        )

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp, vertical = 4.dp),
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            OutlinedButton(
                onClick = {
                    viewModel.updateParamsLive { it.copy(rotQuarter = (it.rotQuarter + 1) % 4) }
                    viewModel.commitHistoryStep("旋转 90°")
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.outlinedButtonColors(contentColor = StudioColors.TextPrimary),
            ) {
                Icon(Icons.Rounded.RotateRight, contentDescription = null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(6.dp))
                Text("旋转 90°", style = MaterialTheme.typography.labelMedium)
            }
            OutlinedButton(
                onClick = {
                    viewModel.updateParamsLive { it.copy(flipH = !it.flipH) }
                    viewModel.commitHistoryStep("水平翻转")
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.outlinedButtonColors(
                    contentColor = if (params.flipH) StudioColors.Accent else StudioColors.TextPrimary,
                ),
            ) {
                Icon(Icons.Rounded.Flip, contentDescription = null, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(6.dp))
                Text("镜像", style = MaterialTheme.typography.labelMedium)
            }
        }
    }
}

@Composable
private fun LightPanel(params: EditParams, viewModel: EditorViewModel) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState())
            .padding(vertical = 6.dp),
    ) {
        PrecisionSlider(
            label = "曝光",
            value = params.exposure,
            valueRange = -3f..3f,
            formatValue = { String.format(Locale.US, "%+.2f EV", it) },
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(exposure = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整曝光") },
        )
        PrecisionSlider(
            label = "亮度",
            value = params.brightness,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(brightness = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整亮度") },
        )
        PrecisionSlider(
            label = "对比度",
            value = params.contrast,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(contrast = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整对比度") },
        )
        PrecisionSlider(
            label = "高光",
            value = params.highlights,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(highlights = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整高光") },
        )
        PrecisionSlider(
            label = "阴影",
            value = params.shadows,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(shadows = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整阴影") },
        )
        PrecisionSlider(
            label = "白色色阶",
            value = params.whites,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(whites = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整白色") },
        )
        PrecisionSlider(
            label = "黑色色阶",
            value = params.blacks,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(blacks = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整黑色") },
        )
    }
}

@Composable
private fun ColorPanel(params: EditParams, viewModel: EditorViewModel) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState())
            .padding(vertical = 6.dp),
    ) {
        PrecisionSlider(
            label = "色温",
            value = params.temp,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(temp = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整色温") },
        )
        PrecisionSlider(
            label = "色调",
            value = params.tint,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(tint = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整色调") },
        )
        PrecisionSlider(
            label = "自然饱和度",
            value = params.vibrance,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(vibrance = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整自然饱和度") },
        )
        PrecisionSlider(
            label = "饱和度",
            value = params.saturation,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(saturation = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整饱和度") },
        )
        PrecisionSlider(
            label = "全局色相",
            value = params.hueShift,
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(hueShift = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整色相") },
        )
    }
}

@Composable
private fun HslPanel(
    params: EditParams,
    selectedBand: Int,
    onSelectBand: (Int) -> Unit,
    viewModel: EditorViewModel,
) {
    val cur = params.hsl.getOrElse(selectedBand) { HslAdjustment() }
    val bandName = HSL_BAND_COLORS.getOrNull(selectedBand)?.first ?: "红"

    fun updateBand(block: (HslAdjustment) -> HslAdjustment) {
        viewModel.updateParamsLive { p ->
            val list = p.hsl.toMutableList()
            while (list.size < 8) list.add(HslAdjustment())
            list[selectedBand] = block(list[selectedBand])
            p.copy(hsl = list)
        }
    }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState())
            .padding(vertical = 8.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            HSL_BAND_COLORS.forEachIndexed { idx, (name, color) ->
                val active = idx == selectedBand
                Column(
                    horizontalAlignment = Alignment.CenterHorizontally,
                    modifier = Modifier
                        .clip(RoundedCornerShape(8.dp))
                        .clickable { onSelectBand(idx) }
                        .padding(horizontal = 4.dp, vertical = 2.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .size(if (active) 24.dp else 20.dp)
                            .clip(CircleShape)
                            .background(color)
                            .border(
                                if (active) 2.dp else 0.dp,
                                if (active) Color.White else Color.Transparent,
                                CircleShape,
                            ),
                    )
                    Spacer(Modifier.height(2.dp))
                    Text(
                        text = name,
                        style = MaterialTheme.typography.labelSmall,
                        color = if (active) Color.White else StudioColors.TextSecondary,
                    )
                }
            }
        }

        Spacer(Modifier.height(4.dp))

        PrecisionSlider(
            label = "${bandName} · 色相",
            value = cur.hue,
            onValueChange = { v -> updateBand { it.copy(hue = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("HSL ${bandName}色相") },
        )
        PrecisionSlider(
            label = "${bandName} · 饱和度",
            value = cur.saturation,
            onValueChange = { v -> updateBand { it.copy(saturation = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("HSL ${bandName}饱和度") },
        )
        PrecisionSlider(
            label = "${bandName} · 明度",
            value = cur.luminance,
            onValueChange = { v -> updateBand { it.copy(luminance = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("HSL ${bandName}明度") },
        )
    }
}

@Composable
private fun RenderPanel(
    state: EditorUiState,
    onPickCubeLut: () -> Unit,
    viewModel: EditorViewModel,
) {
    val params = state.params
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .verticalScroll(rememberScrollState())
            .padding(vertical = 8.dp),
    ) {
        val isHdrSource = state.metadata?.isHdr == true
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text("实时 HDR 预览", style = MaterialTheme.typography.titleMedium)
                val capText = if (state.surfaceCapability.isHdrSurface()) {
                    "表面: ${state.surfaceCapability.label} (峰值 ${String.format(Locale.US, "%.1fx", state.displayHdrRatio)})"
                } else if (!isHdrSource) {
                    "SDR 原图 · ${state.surfaceCapability.label}"
                } else {
                    "表面: ${state.surfaceCapability.label}（点击右上角或开关激活 HDR）"
                }
                Text(
                    text = capText,
                    style = MaterialTheme.typography.labelSmall,
                )
            }
            Switch(
                checked = isHdrSource && state.isHdrPreviewEnabled,
                enabled = isHdrSource,
                onCheckedChange = { viewModel.toggleHdrPreview() },
                colors = SwitchDefaults.colors(checkedThumbColor = Color.White, checkedTrackColor = StudioColors.HdrCyan),
            )
        }

        Spacer(Modifier.height(8.dp))

        Text(
            text = "色调映射曲线 (Tone Mapping)",
            style = MaterialTheme.typography.labelMedium,
            modifier = Modifier.padding(horizontal = 16.dp),
        )
        if (state.surfaceCapability.isHdrSurface()) {
            Text(
                text = "控制 SDR 预览与导出底图 · 切回 SDR 可实时对比曲线效果",
                style = MaterialTheme.typography.labelSmall,
                color = StudioColors.HdrCyan,
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 2.dp),
            )
        }
        Spacer(Modifier.height(6.dp))
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState())
                .padding(horizontal = 16.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            ToneMappingMode.entries.forEach { mode ->
                val active = params.toneMappingMode == mode
                Column(
                    modifier = Modifier
                        .clip(RoundedCornerShape(10.dp))
                        .background(if (active) StudioColors.Accent.copy(alpha = 0.2f) else StudioColors.SurfaceElevated)
                        .border(
                            1.dp,
                            if (active) StudioColors.Accent else StudioColors.CardBorder,
                            RoundedCornerShape(10.dp),
                        )
                        .clickable {
                            viewModel.updateParamsLive { it.copy(toneMappingMode = mode) }
                            viewModel.commitHistoryStep("映射曲线: ${mode.label}")
                        }
                        .padding(horizontal = 12.dp, vertical = 7.dp),
                ) {
                    Text(
                        text = mode.label,
                        style = MaterialTheme.typography.labelMedium,
                        color = if (active) StudioColors.Accent else StudioColors.TextPrimary,
                    )
                    Text(
                        text = mode.subtitle,
                        style = MaterialTheme.typography.labelSmall,
                        maxLines = 1,
                    )
                }
            }
        }

        if (params.toneMappingMode == ToneMappingMode.BT2100_C1) {
            PrecisionSlider(
                label = "高光滚降膝点 (Knee)",
                value = params.shoulderKnee,
                valueRange = 0.15f..0.75f,
                defaultValue = 0.35f,
                formatValue = { String.format(Locale.US, "%.2f", it) },
                onValueChange = { v -> viewModel.updateParamsLive { it.copy(shoulderKnee = v) } },
                onValueChangeFinished = { viewModel.commitHistoryStep("调整映射膝点") },
            )
        } else if (params.toneMappingMode == ToneMappingMode.CUSTOM) {
            ToneMapCurveEditor(
                points = params.customToneCurve,
                shoulderKnee = params.shoulderKnee,
                onPointsChange = { pts -> viewModel.updateParamsLive { it.copy(customToneCurve = pts) } },
                onPointsCommit = { viewModel.commitHistoryStep("调整自定义映射曲线") },
            )
        }

        PrecisionSlider(
            label = "HDR 导出峰值余量",
            value = params.hdrHeadroom,
            valueRange = 1.5f..6.0f,
            defaultValue = 4.0f,
            formatValue = { String.format(Locale.US, "%.1fx", it) },
            onValueChange = { v -> viewModel.updateParamsLive { it.copy(hdrHeadroom = v) } },
            onValueChangeFinished = { viewModel.commitHistoryStep("调整 HDR 峰值") },
        )

        Spacer(Modifier.height(6.dp))

        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 16.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            OutlinedButton(
                onClick = onPickCubeLut,
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.outlinedButtonColors(contentColor = StudioColors.TextPrimary),
            ) {
                Icon(Icons.Rounded.FileOpen, contentDescription = null, modifier = Modifier.size(16.dp))
                Spacer(Modifier.width(6.dp))
                Text(
                    text = state.loadedLutTitle ?: "导入 .cube 3D LUT",
                    style = MaterialTheme.typography.labelMedium,
                    maxLines = 1,
                )
            }
            if (state.loadedLutTitle != null) {
                IconButton(onClick = { viewModel.clearLut() }) {
                    Icon(Icons.Rounded.Close, contentDescription = "清除 LUT", tint = StudioColors.TextSecondary)
                }
            }
        }

        if (state.loadedLutTitle != null) {
            PrecisionSlider(
                label = "LUT 强度",
                value = params.lutStrength,
                valueRange = 0f..1f,
                defaultValue = 1f,
                formatValue = { String.format(Locale.US, "%.0f%%", it * 100f) },
                onValueChange = { v -> viewModel.updateParamsLive { it.copy(lutStrength = v) } },
                onValueChangeFinished = { viewModel.commitHistoryStep("调整 LUT 强度") },
            )
        }
    }
}
