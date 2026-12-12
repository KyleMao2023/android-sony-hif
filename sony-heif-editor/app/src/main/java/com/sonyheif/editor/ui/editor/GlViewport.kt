package com.sonyheif.editor.ui.editor

import android.graphics.PixelFormat
import android.hardware.DataSpace
import android.view.Display
import android.view.SurfaceControl
import android.view.SurfaceHolder
import android.view.SurfaceView
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculateCentroidSize
import androidx.compose.foundation.gestures.calculatePan
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.viewinterop.AndroidView
import com.sonyheif.editor.model.SurfaceCapability
import java.util.function.Consumer
import kotlin.math.abs

@Composable
fun GlViewport(
    viewModel: EditorViewModel,
    zoom: Float,
    panX: Float,
    panY: Float,
    isCropTab: Boolean,
    isHdrSource: Boolean,
    isHdrPreviewEnabled: Boolean,
    hdrHeadroom: Float,
    surfaceCapability: SurfaceCapability,
    displayHdrRatio: Float,
    modifier: Modifier = Modifier,
) {
    val context = LocalContext.current
    val wantHdrSurface = isHdrSource && isHdrPreviewEnabled
    var surfaceViewRef by remember { mutableStateOf<SurfaceView?>(null) }
    var viewportSize by remember { mutableStateOf(IntSize(1, 1)) }

    val latestZoom by rememberUpdatedState(zoom)
    val latestPanX by rememberUpdatedState(panX)
    val latestPanY by rememberUpdatedState(panY)
    val latestCropTab by rememberUpdatedState(isCropTab)

    DisposableEffect(surfaceViewRef, wantHdrSurface) {
        val sv = surfaceViewRef
        val display: Display? = sv?.display ?: runCatching { context.display }.getOrNull()
        var listener: Consumer<Display>? = null
        if (wantHdrSurface && display != null && display.isHdrSdrRatioAvailable) {
            viewModel.setDisplayHdrRatio(display.hdrSdrRatio)
            listener = Consumer<Display> { d ->
                viewModel.setDisplayHdrRatio(d.hdrSdrRatio)
            }
            display.registerHdrSdrRatioChangedListener(context.mainExecutor, listener)
        }
        onDispose {
            if (display != null && listener != null) {
                runCatching { display.unregisterHdrSdrRatioChangedListener(listener) }
            }
        }
    }

    LaunchedEffect(surfaceViewRef, surfaceCapability, wantHdrSurface, hdrHeadroom, displayHdrRatio) {
        val sv = surfaceViewRef ?: return@LaunchedEffect
        val sc = sv.surfaceControl ?: return@LaunchedEffect
        if (!sc.isValid) return@LaunchedEffect
        runCatching {
            val tx = SurfaceControl.Transaction()
            if (wantHdrSurface && surfaceCapability == SurfaceCapability.HDR_10BIT_HLG) {
                tx.setDataSpace(sc, DataSpace.DATASPACE_BT2020_HLG)
                tx.apply()
            } else if (wantHdrSurface && surfaceCapability == SurfaceCapability.HDR_FP16_SCRGB) {
                val desired = hdrHeadroom.coerceIn(1.25f, 3.0f)
                val current = displayHdrRatio.coerceIn(1f, desired)
                tx.setDataSpace(sc, DataSpace.DATASPACE_SCRGB_LINEAR)
                tx.setExtendedRangeBrightness(sc, current, desired)
                tx.apply()
            } else if (!wantHdrSurface &&
                (surfaceCapability == SurfaceCapability.SDR_10BIT_P3 || surfaceCapability == SurfaceCapability.SDR_8BIT_P3)
            ) {
                tx.setDataSpace(sc, DataSpace.DATASPACE_DISPLAY_P3)
                tx.apply()
            } else if (!wantHdrSurface && surfaceCapability == SurfaceCapability.SDR_8BIT_SRGB) {
                tx.setDataSpace(sc, DataSpace.DATASPACE_SRGB)
                tx.apply()
            }
        }
    }

    Box(
        modifier = modifier
            .onSizeChanged { viewportSize = it }
            .pointerInput(isCropTab) {
                if (isCropTab) return@pointerInput
                detectTapGestures(
                    onDoubleTap = {
                        if (latestZoom > 1.1f) {
                            viewModel.resetViewportTransform()
                        } else {
                            viewModel.updateViewportTransform(2.5f, 0f, 0f)
                        }
                    },
                    onLongPress = {
                        viewModel.setComparingOriginal(true)
                    },
                    onPress = {
                        tryAwaitRelease()
                        viewModel.setComparingOriginal(false)
                    },
                )
            }
            .pointerInput(isCropTab, viewportSize) {
                if (isCropTab) return@pointerInput
                awaitEachGesture {
                    awaitFirstDown(requireUnconsumed = false)
                    do {
                        val event = awaitPointerEvent()
                        val canceled = event.changes.any { it.isConsumed }
                        if (!canceled) {
                            val zoomChange = event.calculateZoom()
                            val panChange = event.calculatePan()
                            val centroid = event.calculateCentroidSize(useCurrent = false)
                            if (abs(zoomChange - 1f) > 0.002f || (latestZoom > 1.02f && panChange.getDistance() > 0.5f) || (centroid > 0f && event.changes.size >= 2)) {
                                val nextZoom = (latestZoom * zoomChange).coerceIn(1f, 12f)
                                val w = viewportSize.width.coerceAtLeast(1).toFloat()
                                val h = viewportSize.height.coerceAtLeast(1).toFloat()
                                val dx = panChange.x / w
                                val dy = panChange.y / h
                                viewModel.updateViewportTransform(
                                    zoom = nextZoom,
                                    panX = latestPanX + dx,
                                    panY = latestPanY + dy,
                                )
                                event.changes.forEach { it.consume() }
                            }
                        }
                    } while (event.changes.any { it.pressed })
                }
            },
    ) {
        key(wantHdrSurface) {
            AndroidView(
                modifier = Modifier.fillMaxSize(),
                factory = { ctx ->
                    SurfaceView(ctx).apply {
                        holder.setFormat(PixelFormat.RGBA_1010102)
                        holder.addCallback(object : SurfaceHolder.Callback {
                            override fun surfaceCreated(holder: SurfaceHolder) {
                                viewModel.attachSurface(holder.surface, wantHdrSurface)
                            }

                            override fun surfaceChanged(
                                holder: SurfaceHolder,
                                format: Int,
                                width: Int,
                                height: Int,
                            ) {
                                viewModel.resizeSurface(width, height)
                            }

                            override fun surfaceDestroyed(holder: SurfaceHolder) {
                                viewModel.detachSurface(holder.surface)
                            }
                        })
                        surfaceViewRef = this
                    }
                },
            )
        }
    }
}
