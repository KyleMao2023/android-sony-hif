package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.Redo
import androidx.compose.material.icons.automirrored.rounded.Undo
import androidx.compose.material.icons.rounded.BarChart
import androidx.compose.material.icons.rounded.History
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.model.AspectRatioPreset
import com.sonyheif.editor.ui.theme.StudioColors
import java.util.Locale

@Composable
fun EditorScreen(
    state: EditorUiState,
    viewModel: EditorViewModel,
    onBack: () -> Unit,
    onPickCubeLut: () -> Unit,
    onShareExported: () -> Unit,
    onViewExported: () -> Unit,
) {
    var showHistorySheet by remember { mutableStateOf(false) }
    var showExportSheet by remember { mutableStateOf(false) }
    var selectedAspect by remember { mutableStateOf(AspectRatioPreset.FREE) }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(StudioColors.Bg)
            .navigationBarsPadding(),
    ) {
        // Top Darkroom App Bar
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(Color(0xFF0E1016))
                .statusBarsPadding()
                .padding(horizontal = 8.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            IconButton(onClick = onBack) {
                Icon(Icons.AutoMirrored.Rounded.ArrowBack, contentDescription = "返回", tint = StudioColors.TextPrimary)
            }

            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = state.loadedPhoto?.displayName ?: "加载中...",
                    style = MaterialTheme.typography.titleMedium,
                    maxLines = 1,
                )
                state.metadata?.let { meta ->
                    Row(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Text(
                            text = "${meta.width}×${meta.height} · ${meta.formatLabel()}",
                            style = MaterialTheme.typography.labelSmall,
                            color = if (meta.isHdr) StudioColors.HdrCyan else StudioColors.TextSecondary,
                        )
                    }
                }
            }

            IconButton(
                onClick = viewModel::undo,
                enabled = state.activeStepIndex > 0,
            ) {
                Icon(
                    Icons.AutoMirrored.Rounded.Undo,
                    contentDescription = "撤销",
                    tint = if (state.activeStepIndex > 0) StudioColors.TextPrimary else StudioColors.TextSecondary.copy(alpha = 0.35f),
                )
            }
            IconButton(
                onClick = viewModel::redo,
                enabled = state.activeStepIndex in 0 until state.historySteps.lastIndex,
            ) {
                Icon(
                    Icons.AutoMirrored.Rounded.Redo,
                    contentDescription = "重做",
                    tint = if (state.activeStepIndex in 0 until state.historySteps.lastIndex) StudioColors.TextPrimary else StudioColors.TextSecondary.copy(alpha = 0.35f),
                )
            }
            IconButton(onClick = { showHistorySheet = true }) {
                Icon(Icons.Rounded.History, contentDescription = "历史记录", tint = StudioColors.TextPrimary)
            }
            IconButton(onClick = viewModel::toggleHistogram) {
                Icon(
                    Icons.Rounded.BarChart,
                    contentDescription = "直方图",
                    tint = if (state.showHistogram) StudioColors.Accent else StudioColors.TextSecondary,
                )
            }

            Spacer(Modifier.width(4.dp))
            Button(
                onClick = {
                    viewModel.clearExportState()
                    showExportSheet = true
                },
                enabled = !state.isLoading && state.metadata != null,
                shape = RoundedCornerShape(10.dp),
                colors = ButtonDefaults.buttonColors(containerColor = StudioColors.Accent),
            ) {
                Text("导出", style = MaterialTheme.typography.labelMedium, color = Color.White)
            }
        }

        // Main GPU Viewport + Overlays
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .weight(1f)
                .background(StudioColors.Bg),
        ) {
            GlViewport(
                viewModel = viewModel,
                zoom = state.zoom,
                panX = state.panX,
                panY = state.panY,
                isCropTab = state.activeTab == EditorTab.CROP,
                isHdrSource = state.metadata?.isHdr == true,
                isHdrPreviewEnabled = state.isHdrPreviewEnabled,
                hdrHeadroom = state.params.hdrHeadroom,
                surfaceCapability = state.surfaceCapability,
                displayHdrRatio = state.displayHdrRatio,
                modifier = Modifier.fillMaxSize(),
            )

            // Instant HEIF thumbnail placeholder while 60MP primary decodes
            if (state.isLoading) {
                val thumb = state.previewThumb
                if (thumb != null) {
                    Image(
                        bitmap = thumb.asImageBitmap(),
                        contentDescription = null,
                        contentScale = ContentScale.Fit,
                        modifier = Modifier.fillMaxSize(),
                    )
                }
                Box(
                    modifier = Modifier
                        .align(Alignment.Center)
                        .clip(RoundedCornerShape(14.dp))
                        .background(Color(0xCC0D1017))
                        .padding(horizontal = 20.dp, vertical = 14.dp),
                ) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        CircularProgressIndicator(
                            modifier = Modifier.size(20.dp),
                            strokeWidth = 2.5.dp,
                            color = StudioColors.Accent,
                        )
                        Spacer(Modifier.width(12.dp))
                        Text("正在解码 10-bit 线性数据...", style = MaterialTheme.typography.bodyMedium)
                    }
                }
            }

            if (state.loadError != null) {
                Box(
                    modifier = Modifier
                        .align(Alignment.Center)
                        .clip(RoundedCornerShape(14.dp))
                        .background(Color(0xDD1A1014))
                        .padding(18.dp),
                ) {
                    Text(state.loadError, color = StudioColors.DangerRed)
                }
            }

            // Crop Overlay when on Crop Tab
            if (!state.isLoading && state.activeTab == EditorTab.CROP && state.metadata != null) {
                val resolvedAspectLock = when (selectedAspect) {
                    AspectRatioPreset.FREE -> null
                    AspectRatioPreset.ORIGINAL -> {
                        val rw = if (state.params.rotQuarter and 1 != 0) state.metadata.height else state.metadata.width
                        val rh = if (state.params.rotQuarter and 1 != 0) state.metadata.width else state.metadata.height
                        rw.toFloat() / rh.coerceAtLeast(1)
                    }
                    else -> selectedAspect.ratio
                }
                CropOverlay(
                    srcWidth = state.metadata.width,
                    srcHeight = state.metadata.height,
                    rotQuarter = state.params.rotQuarter,
                    cropLeft = state.params.cropLeft,
                    cropTop = state.params.cropTop,
                    cropRight = state.params.cropRight,
                    cropBottom = state.params.cropBottom,
                    aspectRatioLock = resolvedAspectLock,
                    onCropChange = { l, t, r, b ->
                        viewModel.updateParamsLive {
                            it.copy(cropLeft = l, cropTop = t, cropRight = r, cropBottom = b)
                        }
                    },
                    onCropCommit = { viewModel.commitHistoryStep("自由裁剪") },
                )
            }

            // Top-left Histogram
            if (state.showHistogram && !state.isLoading && state.activeTab != EditorTab.CROP) {
                HistogramOverlay(
                    histogram = state.histogram,
                    isHdr = state.metadata?.isHdr == true,
                    modifier = Modifier
                        .align(Alignment.TopStart)
                        .padding(12.dp),
                )
            }

            // Top-right HDR / Zoom / Before-After pills
            Row(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(12.dp),
                horizontalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                if (state.isComparingOriginal) {
                    StatusPill(text = "原图对比", accent = StudioColors.Accent)
                }
                if (state.zoom > 1.05f) {
                    StatusPill(
                        text = String.format(Locale.US, "%.1fx%s", state.zoom, if (state.zoom > 1.55f) " 1:1" else ""),
                        accent = StudioColors.TextPrimary,
                        onClick = viewModel::resetViewportTransform,
                    )
                }
                if (state.metadata?.isHdr == true) {
                    StatusPill(
                        text = if (state.isHdrPreviewEnabled) "HDR" else "SDR",
                        accent = if (state.isHdrPreviewEnabled) StudioColors.HdrCyan else StudioColors.TextSecondary,
                        onClick = viewModel::toggleHdrPreview,
                    )
                }
            }
        }

        // Bottom Controls
        EditorToolBarAndPanel(
            state = state,
            selectedAspect = selectedAspect,
            onSelectAspect = { selectedAspect = it },
            onPickCubeLut = onPickCubeLut,
            viewModel = viewModel,
        )
    }

    if (showHistorySheet) {
        HistorySheet(
            steps = state.historySteps,
            activeStepIndex = state.activeStepIndex,
            hasCopiedRecipe = state.copiedRecipe != null,
            onJumpToStep = { idx ->
                viewModel.jumpToHistoryStep(idx)
                showHistorySheet = false
            },
            onCopyRecipe = viewModel::copyRecipe,
            onPasteRecipe = {
                viewModel.pasteRecipe()
                showHistorySheet = false
            },
            onResetAll = {
                viewModel.resetAllEdits()
                showHistorySheet = false
            },
            onDismiss = { showHistorySheet = false },
        )
    }

    if (showExportSheet) {
        ExportSheet(
            isHdrSource = state.metadata?.isHdr == true,
            exportState = state.exportState,
            onExport = viewModel::exportPhoto,
            onShareExported = onShareExported,
            onViewExported = onViewExported,
            onDismiss = { showExportSheet = false },
        )
    }
}

@Composable
private fun StatusPill(
    text: String,
    accent: Color,
    onClick: (() -> Unit)? = null,
) {
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(8.dp))
            .background(Color(0xB30C0E14))
            .then(if (onClick != null) Modifier.clickable(onClick = onClick) else Modifier)
            .padding(horizontal = 8.dp, vertical = 4.dp),
    ) {
        Text(text = text, style = MaterialTheme.typography.labelSmall, color = accent)
    }
}
