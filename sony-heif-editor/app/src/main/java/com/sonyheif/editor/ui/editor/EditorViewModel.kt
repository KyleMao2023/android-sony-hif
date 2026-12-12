package com.sonyheif.editor.ui.editor

import android.app.Application
import android.graphics.Bitmap
import android.graphics.Gainmap
import android.net.Uri
import android.view.Surface
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.sonyheif.editor.data.HistoryRepository
import com.sonyheif.editor.io.ImageLoader
import com.sonyheif.editor.io.LoadedPhoto
import com.sonyheif.editor.io.UltraHdrExifWriter
import com.sonyheif.editor.math.CubeLutData
import com.sonyheif.editor.math.CubeLutParser
import com.sonyheif.editor.math.CurveSpline
import com.sonyheif.editor.model.EditParams
import com.sonyheif.editor.model.EditRecord
import com.sonyheif.editor.model.ExportFormat
import com.sonyheif.editor.model.ExportResolution
import com.sonyheif.editor.model.HistogramData
import com.sonyheif.editor.model.HistoryStep
import com.sonyheif.editor.model.PhotoMetadata
import com.sonyheif.editor.model.SurfaceCapability
import com.sonyheif.editor.model.ToneMappingMode
import com.sonyheif.editor.nativebridge.NativeEditorBridge
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.ByteArrayOutputStream
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.UUID
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean

enum class EditorTab(val label: String) {
    CROP("裁剪"),
    LIGHT("光影"),
    COLOR("色彩"),
    CURVE("曲线"),
    HSL("HSL"),
    RENDER("渲染"),
}

data class RecentEditItem(
    val record: EditRecord,
    val thumb: Bitmap?,
)

data class ExportState(
    val isExporting: Boolean = false,
    val progress: Float = 0f,
    val exportedUri: Uri? = null,
    val exportedFileName: String? = null,
    val exportedHasGainmap: Boolean = false,
    val error: String? = null,
)

data class EditorUiState(
    val hasActivePhoto: Boolean = false,
    val isLoading: Boolean = false,
    val loadError: String? = null,
    val previewThumb: Bitmap? = null,
    val loadedPhoto: LoadedPhoto? = null,
    val metadata: PhotoMetadata? = null,
    val params: EditParams = EditParams(),
    val historySteps: List<HistoryStep> = emptyList(),
    val activeStepIndex: Int = -1,
    val activeTab: EditorTab = EditorTab.LIGHT,
    val selectedHslBand: Int = 0,
    val zoom: Float = 1f,
    val panX: Float = 0f,
    val panY: Float = 0f,
    val isComparingOriginal: Boolean = false,
    val isHdrPreviewEnabled: Boolean = false,
    val displayHdrRatio: Float = 1f,
    val surfaceCapability: SurfaceCapability = SurfaceCapability.SDR_8BIT_SRGB,
    val showHistogram: Boolean = true,
    val histogram: HistogramData? = null,
    val recentEdits: List<RecentEditItem> = emptyList(),
    val totalMetadataBytes: Long = 0L,
    val copiedRecipe: EditParams? = null,
    val loadedLutTitle: String? = null,
    val exportState: ExportState = ExportState(),
)

class EditorViewModel(application: Application) : AndroidViewModel(application) {

    private val bridge = NativeEditorBridge()
    private val historyRepo = HistoryRepository(application)
    private val lutsDir = File(application.filesDir, "luts").apply { mkdirs() }
    private val glExecutor = Executors.newSingleThreadExecutor { r ->
        Thread(r, "SonyGlPreviewThread")
    }
    private val renderQueued = AtomicBoolean(false)
    private val histogramQueued = AtomicBoolean(false)

    private val _uiState = MutableStateFlow(EditorUiState())
    val uiState: StateFlow<EditorUiState> = _uiState.asStateFlow()

    private var activeLut: CubeLutData? = null
    private var saveJob: Job? = null
    private var loadJob: Job? = null
    @Volatile
    private var activeSurface: Surface? = null

    init {
        refreshRecentEdits()
    }

    fun refreshRecentEdits() {
        viewModelScope.launch(Dispatchers.IO) {
            val records = historyRepo.listRecent()
            val items = records.map { rec ->
                RecentEditItem(rec, historyRepo.loadThumbBitmap(rec.fingerprint))
            }
            val bytes = historyRepo.totalMetadataBytes()
            _uiState.update { it.copy(recentEdits = items, totalMetadataBytes = bytes) }
        }
    }

    fun deleteRecentRecord(fingerprint: String) {
        viewModelScope.launch(Dispatchers.IO) {
            historyRepo.deleteRecord(fingerprint)
            refreshRecentEdits()
        }
    }

    fun openPhoto(uri: Uri) {
        loadJob?.cancel()
        loadJob = viewModelScope.launch {
            _uiState.update {
                it.copy(
                    hasActivePhoto = true,
                    isLoading = true,
                    loadError = null,
                    previewThumb = null,
                    zoom = 1f,
                    panX = 0f,
                    panY = 0f,
                    exportState = ExportState(),
                )
            }
            try {
                val appCtx = getApplication<Application>()
                val loaded = withContext(Dispatchers.IO) {
                    ImageLoader.loadIntoBridge(appCtx, uri, bridge) { thumb ->
                        _uiState.update { s -> s.copy(previewThumb = thumb) }
                    }
                }

                val existing = withContext(Dispatchers.IO) {
                    historyRepo.loadRecord(loaded.fingerprint)
                }

                val steps: List<HistoryStep>
                val activeIdx: Int
                val initialParams: EditParams
                if (existing != null && existing.steps.isNotEmpty()) {
                    steps = existing.steps
                    activeIdx = existing.activeStepIndex.coerceIn(0, steps.lastIndex)
                    initialParams = steps[activeIdx].params
                } else {
                    initialParams = EditParams()
                    steps = listOf(
                        HistoryStep(
                            id = UUID.randomUUID().toString(),
                            label = "原图",
                            timestampMs = System.currentTimeMillis(),
                            params = initialParams,
                        )
                    )
                    activeIdx = 0
                }

                restoreLutIfNeeded(initialParams.lutName)

                _uiState.update {
                    it.copy(
                        isLoading = false,
                        loadedPhoto = loaded,
                        metadata = loaded.metadata,
                        params = initialParams,
                        historySteps = steps,
                        activeStepIndex = activeIdx,
                        isHdrPreviewEnabled = false,
                    )
                }

                glExecutor.execute {
                    bridge.uploadProxy()
                    syncCurveToGl(initialParams)
                    syncToneMapToGl(initialParams)
                    syncLutToGl()
                }
                scheduleRender(withHistogram = true)
            } catch (t: Throwable) {
                _uiState.update {
                    it.copy(
                        isLoading = false,
                        loadError = t.message ?: "无法打开该照片",
                    )
                }
            }
        }
    }

    fun closeEditor() {
        flushSaveRecordNow()
        _uiState.update {
            it.copy(
                hasActivePhoto = false,
                isLoading = false,
                loadError = null,
                previewThumb = null,
                loadedPhoto = null,
                metadata = null,
                histogram = null,
                exportState = ExportState(),
            )
        }
        refreshRecentEdits()
    }

    fun attachSurface(surface: Surface, requestHdrSurface: Boolean) {
        glExecutor.execute {
            activeSurface = surface
            val cap = bridge.attachSurface(surface, requestHdrSurface)
            _uiState.update {
                it.copy(
                    surfaceCapability = cap,
                    displayHdrRatio = if (cap.isHdrSurface()) it.displayHdrRatio else 1f,
                )
            }
            val p = _uiState.value.params
            syncCurveToGl(p)
            syncToneMapToGl(p)
            syncLutToGl()
            renderNow()
            computeHistogramNow()
        }
    }

    fun resizeSurface(width: Int, height: Int) {
        glExecutor.execute {
            bridge.resizeSurface(width, height)
            renderNow()
        }
    }

    fun detachSurface(surface: Surface) {
        glExecutor.execute {
            if (activeSurface === surface) {
                activeSurface = null
                bridge.detachSurface()
            }
        }
    }

    fun setDisplayHdrRatio(ratio: Float) {
        val clamped = ratio.coerceIn(1f, 8f)
        if (kotlin.math.abs(_uiState.value.displayHdrRatio - clamped) < 0.02f) return
        _uiState.update { it.copy(displayHdrRatio = clamped) }
        scheduleRender(withHistogram = false)
    }

    fun setActiveTab(tab: EditorTab) {
        _uiState.update { it.copy(activeTab = tab) }
        scheduleRender(withHistogram = false)
    }

    fun setSelectedHslBand(band: Int) {
        _uiState.update { it.copy(selectedHslBand = band.coerceIn(0, 7)) }
    }

    fun toggleHdrPreview() {
        if (_uiState.value.metadata?.isHdr != true) return
        _uiState.update { it.copy(isHdrPreviewEnabled = !it.isHdrPreviewEnabled) }
        scheduleRender(withHistogram = false)
    }

    fun toggleHistogram() {
        _uiState.update { it.copy(showHistogram = !it.showHistogram) }
        if (_uiState.value.showHistogram) {
            scheduleRender(withHistogram = true)
        }
    }

    fun setComparingOriginal(comparing: Boolean) {
        if (_uiState.value.isComparingOriginal == comparing) return
        _uiState.update { it.copy(isComparingOriginal = comparing) }
        scheduleRender(withHistogram = false)
    }

    fun updateViewportTransform(zoom: Float, panX: Float, panY: Float) {
        val z = zoom.coerceIn(1f, 12f)
        val maxPan = (z - 1f).coerceAtLeast(0f) * 0.5f + 0.15f
        val px = if (z <= 1.01f) 0f else panX.coerceIn(-maxPan, maxPan)
        val py = if (z <= 1.01f) 0f else panY.coerceIn(-maxPan, maxPan)
        _uiState.update { it.copy(zoom = z, panX = px, panY = py) }
        scheduleRender(withHistogram = false)
    }

    fun resetViewportTransform() {
        _uiState.update { it.copy(zoom = 1f, panX = 0f, panY = 0f) }
        scheduleRender(withHistogram = false)
    }

    fun updateParamsLive(transform: (EditParams) -> EditParams) {
        val prev = _uiState.value.params
        val next = transform(prev)
        if (next == prev) return
        _uiState.update { it.copy(params = next) }
        if (next.curves != prev.curves) {
            glExecutor.execute { syncCurveToGl(next) }
        }
        if (next.toneMappingMode != prev.toneMappingMode || next.customToneCurve != prev.customToneCurve) {
            glExecutor.execute { syncToneMapToGl(next) }
        }
        scheduleRender(withHistogram = true)
    }

    fun commitHistoryStep(label: String) {
        val s = _uiState.value
        val active = s.historySteps.getOrNull(s.activeStepIndex)?.params
        if (active == s.params) return
        val baseList = if (s.activeStepIndex >= 0) {
            s.historySteps.subList(0, s.activeStepIndex + 1)
        } else {
            emptyList()
        }
        val step = HistoryStep(
            id = UUID.randomUUID().toString(),
            label = label,
            timestampMs = System.currentTimeMillis(),
            params = s.params,
        )
        val updated = baseList + step
        _uiState.update {
            it.copy(
                historySteps = updated,
                activeStepIndex = updated.lastIndex,
            )
        }
        scheduleSaveRecord()
    }

    fun undo() {
        val s = _uiState.value
        if (s.activeStepIndex <= 0) return
        jumpToHistoryStep(s.activeStepIndex - 1)
    }

    fun redo() {
        val s = _uiState.value
        if (s.activeStepIndex >= s.historySteps.lastIndex) return
        jumpToHistoryStep(s.activeStepIndex + 1)
    }

    fun jumpToHistoryStep(index: Int) {
        val s = _uiState.value
        val step = s.historySteps.getOrNull(index) ?: return
        val nextParams = step.params
        _uiState.update {
            it.copy(
                activeStepIndex = index,
                params = nextParams,
            )
        }
        viewModelScope.launch(Dispatchers.IO) {
            restoreLutIfNeeded(nextParams.lutName)
            glExecutor.execute {
                syncCurveToGl(nextParams)
                syncToneMapToGl(nextParams)
                syncLutToGl()
            }
            scheduleRender(withHistogram = true)
        }
        scheduleSaveRecord()
    }

    fun resetAllEdits() {
        val orig = EditParams()
        activeLut = null
        _uiState.update { it.copy(params = orig, loadedLutTitle = null) }
        glExecutor.execute {
            bridge.updateCurveLut(null)
            bridge.updateToneMapLut(null)
            bridge.update3dLut(0, null)
        }
        commitHistoryStep("恢复原图")
        scheduleRender(withHistogram = true)
    }

    fun copyRecipe() {
        _uiState.update { it.copy(copiedRecipe = it.params) }
    }

    fun pasteRecipe() {
        val recipe = _uiState.value.copiedRecipe ?: return
        val cur = _uiState.value.params
        // Preserve current photo's crop/rotation while pasting color/tone adjustments
        val merged = recipe.copy(
            cropLeft = cur.cropLeft,
            cropTop = cur.cropTop,
            cropRight = cur.cropRight,
            cropBottom = cur.cropBottom,
            rotQuarter = cur.rotQuarter,
            straightenDeg = cur.straightenDeg,
            flipH = cur.flipH,
            flipV = cur.flipV,
        )
        _uiState.update { it.copy(params = merged) }
        viewModelScope.launch(Dispatchers.IO) {
            restoreLutIfNeeded(merged.lutName)
            glExecutor.execute {
                syncCurveToGl(merged)
                syncToneMapToGl(merged)
                syncLutToGl()
            }
            commitHistoryStep("粘贴配方")
            scheduleRender(withHistogram = true)
        }
    }

    fun importCubeLut(uri: Uri) {
        viewModelScope.launch(Dispatchers.IO) {
            val app = getApplication<Application>()
            val name = ImageLoader.queryDisplayName(app, uri)
            val rawBytes = app.contentResolver.openInputStream(uri)?.use { it.readBytes() } ?: return@launch
            val parsed = runCatching {
                CubeLutParser.parse(rawBytes.inputStream(), name.removeSuffix(".cube"))
            }.getOrNull() ?: return@launch

            val safeKey = name.replace(Regex("[^A-Za-z0-9._-]"), "_")
            File(lutsDir, safeKey).writeBytes(rawBytes)
            activeLut = parsed
            _uiState.update {
                it.copy(
                    loadedLutTitle = parsed.title ?: safeKey,
                    params = it.params.copy(lutName = safeKey, lutStrength = 1.0f),
                )
            }
            glExecutor.execute { syncLutToGl() }
            commitHistoryStep("3D LUT: ${parsed.title ?: safeKey}")
            scheduleRender(withHistogram = true)
        }
    }

    fun clearLut() {
        activeLut = null
        _uiState.update {
            it.copy(
                loadedLutTitle = null,
                params = it.params.copy(lutName = null),
            )
        }
        glExecutor.execute { bridge.update3dLut(0, null) }
        commitHistoryStep("移除 LUT")
        scheduleRender(withHistogram = true)
    }

    fun exportPhoto(
        format: ExportFormat,
        resolution: ExportResolution,
        quality: Int,
    ) {
        val s = _uiState.value
        val loaded = s.loadedPhoto ?: return
        if (s.exportState.isExporting) return

        _uiState.update {
            it.copy(exportState = ExportState(isExporting = true, progress = 0f))
        }

        viewModelScope.launch(Dispatchers.Default) {
            try {
                val colorSpaceMode = if (format == ExportFormat.SDR_SRGB_JPEG) 1 else 0
                val wantGainmap = (format == ExportFormat.ULTRA_HDR_JPEG) && (loaded.metadata.isHdr)
                val lut = activeLut

                val bundle = bridge.export(
                    params = s.params,
                    lutSize = lut?.size ?: 0,
                    lutRgba = lut?.rgba,
                    maxLongEdge = resolution.maxLongEdge,
                    colorSpaceMode = colorSpaceMode,
                    generateGainmap = wantGainmap,
                ) { done, total ->
                    val frac = if (total > 0) done.toFloat() / total else 0f
                    _uiState.update { st ->
                        st.copy(exportState = st.exportState.copy(progress = frac.coerceIn(0f, 0.95f)))
                    }
                }

                val hasGainmap = bundle.gainmapBitmap != null && bundle.gainmapMaxRatio >= 1.25f
                if (hasGainmap && bundle.gainmapBitmap != null) {
                    val gm = Gainmap(bundle.gainmapBitmap)
                    val r = bundle.gainmapMaxRatio
                    gm.setRatioMin(1f, 1f, 1f)
                    gm.setRatioMax(r, r, r)
                    gm.setGamma(1f, 1f, 1f)
                    gm.setEpsilonSdr(0f, 0f, 0f)
                    gm.setEpsilonHdr(0f, 0f, 0f)
                    gm.setDisplayRatioForFullHdr(r)
                    gm.setMinDisplayRatioForHdrTransition(1f)
                    bundle.baseBitmap.gainmap = gm
                }

                val bos = ByteArrayOutputStream(8 * 1024 * 1024)
                bundle.baseBitmap.compress(Bitmap.CompressFormat.JPEG, quality.coerceIn(60, 100), bos)
                val outW = bundle.baseBitmap.width
                val outH = bundle.baseBitmap.height
                bundle.baseBitmap.recycle()
                bundle.gainmapBitmap?.recycle()

                val rawJpeg = bos.toByteArray()
                val appCtx = getApplication<Application>()
                val app1Exif = UltraHdrExifWriter.buildApp1ExifSegment(
                    context = appCtx,
                    sourceExifTiff = bridge.getExifTiff(),
                    sourceUriExif = loaded.uriExifAttributes,
                    outWidth = outW,
                    outHeight = outH,
                )
                val finalJpeg = if (app1Exif != null) {
                    UltraHdrExifWriter.injectExifPreservingMpf(rawJpeg, app1Exif)
                } else {
                    rawJpeg
                }

                val baseName = loaded.displayName.substringBeforeLast('.')
                val stamp = SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date())
                val suffix = if (hasGainmap) "UHDR" else if (format == ExportFormat.SDR_P3_JPEG) "P3" else "sRGB"
                val outName = "${baseName}_${suffix}_${stamp}.jpg"
                val savedUri = UltraHdrExifWriter.saveJpegToMediaStore(appCtx, outName, finalJpeg)

                _uiState.update {
                    it.copy(
                        exportState = ExportState(
                            isExporting = false,
                            progress = 1f,
                            exportedUri = savedUri,
                            exportedFileName = outName,
                            exportedHasGainmap = hasGainmap,
                        )
                    )
                }
            } catch (t: Throwable) {
                _uiState.update {
                    it.copy(
                        exportState = ExportState(
                            isExporting = false,
                            error = t.message ?: "导出失败",
                        )
                    )
                }
            }
        }
    }

    fun clearExportState() {
        _uiState.update { it.copy(exportState = ExportState()) }
    }

    private fun restoreLutIfNeeded(lutName: String?) {
        if (lutName.isNullOrBlank()) {
            activeLut = null
            _uiState.update { it.copy(loadedLutTitle = null) }
            return
        }
        val f = File(lutsDir, lutName)
        if (f.exists()) {
            val parsed = runCatching {
                f.inputStream().use { CubeLutParser.parse(it, lutName.removeSuffix(".cube")) }
            }.getOrNull()
            activeLut = parsed
            _uiState.update { it.copy(loadedLutTitle = parsed?.title ?: lutName) }
        }
    }

    private fun syncCurveToGl(params: EditParams) {
        if (params.curves.isIdentity()) {
            bridge.updateCurveLut(null)
        } else {
            bridge.updateCurveLut(CurveSpline.buildRgbaLut256(params.curves))
        }
    }

    private fun syncToneMapToGl(params: EditParams) {
        if (params.toneMappingMode == ToneMappingMode.CUSTOM) {
            bridge.updateToneMapLut(CurveSpline.evaluateLut(params.customToneCurve, 256))
        } else {
            bridge.updateToneMapLut(null)
        }
    }

    private fun syncLutToGl() {
        val lut = activeLut
        if (lut == null) {
            bridge.update3dLut(0, null)
        } else {
            bridge.update3dLut(lut.size, lut.rgba)
        }
    }

    private fun scheduleRender(withHistogram: Boolean) {
        if (withHistogram) histogramQueued.set(true)
        if (renderQueued.compareAndSet(false, true)) {
            glExecutor.execute {
                renderQueued.set(false)
                renderNow()
                if (histogramQueued.compareAndSet(true, false) && _uiState.value.showHistogram) {
                    computeHistogramNow()
                }
            }
        }
    }

    private fun renderNow() {
        val s = _uiState.value
        if (!s.hasActivePhoto || s.metadata == null) return
        bridge.renderFrame(
            params = s.params,
            zoom = s.zoom,
            panX = s.panX,
            panY = s.panY,
            bypassCrop = (s.activeTab == EditorTab.CROP),
            bypassEdits = s.isComparingOriginal,
            hdrPreviewEnabled = s.isHdrPreviewEnabled,
            displayHdrRatio = s.displayHdrRatio,
        )
    }

    private fun computeHistogramNow() {
        val s = _uiState.value
        if (!s.hasActivePhoto || s.metadata == null || !s.showHistogram) return
        val hist = bridge.computeHistogram(
            params = s.params,
            hdrPreviewEnabled = s.isHdrPreviewEnabled,
            displayHdrRatio = s.displayHdrRatio,
        )
        if (hist != null) {
            _uiState.update { it.copy(histogram = hist) }
        }
    }

    private fun scheduleSaveRecord() {
        saveJob?.cancel()
        saveJob = viewModelScope.launch(Dispatchers.IO) {
            delay(400)
            persistCurrentRecord()
        }
    }

    private fun flushSaveRecordNow() {
        saveJob?.cancel()
        val s = _uiState.value
        val loaded = s.loadedPhoto ?: return
        val meta = s.metadata ?: return
        viewModelScope.launch(Dispatchers.IO) {
            persistRecord(loaded, meta, s.params, s.historySteps, s.activeStepIndex)
        }
    }

    private fun persistCurrentRecord() {
        val s = _uiState.value
        val loaded = s.loadedPhoto ?: return
        val meta = s.metadata ?: return
        persistRecord(loaded, meta, s.params, s.historySteps, s.activeStepIndex)
    }

    private fun persistRecord(
        loaded: LoadedPhoto,
        meta: PhotoMetadata,
        params: EditParams,
        steps: List<HistoryStep>,
        activeStepIndex: Int,
    ) {
        if (steps.isEmpty()) return
        val lut = activeLut
        val thumb = runCatching {
            val bundle = bridge.export(
                params = params,
                lutSize = lut?.size ?: 0,
                lutRgba = lut?.rgba,
                maxLongEdge = 240,
                colorSpaceMode = 1,
                generateGainmap = false,
                progressListener = null,
            )
            bundle.gainmapBitmap?.recycle()
            bundle.baseBitmap
        }.getOrNull()

        val record = EditRecord(
            fingerprint = loaded.fingerprint,
            sourceUri = loaded.uri.toString(),
            displayName = loaded.displayName,
            formatTag = meta.formatLabel(),
            width = meta.width,
            height = meta.height,
            isHdr = meta.isHdr,
            updatedAtMs = System.currentTimeMillis(),
            activeStepIndex = activeStepIndex.coerceIn(0, steps.lastIndex),
            steps = steps,
        )
        try {
            historyRepo.saveRecord(record, thumb)
        } finally {
            thumb?.recycle()
        }
    }

    override fun onCleared() {
        super.onCleared()
        glExecutor.execute {
            bridge.close()
        }
        glExecutor.shutdown()
    }
}
