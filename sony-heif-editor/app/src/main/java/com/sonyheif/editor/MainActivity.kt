package com.sonyheif.editor

import android.content.Intent
import android.content.pm.ActivityInfo
import android.net.Uri
import android.os.Build
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import com.sonyheif.editor.ui.editor.EditorScreen
import com.sonyheif.editor.ui.editor.EditorViewModel
import com.sonyheif.editor.ui.home.HomeScreen
import com.sonyheif.editor.ui.theme.SonyEditorTheme

class MainActivity : ComponentActivity() {

    private val viewModel: EditorViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        window.colorMode = ActivityInfo.COLOR_MODE_WIDE_COLOR_GAMUT

        val initialUri = extractIncomingUri(intent)

        setContent {
            SonyEditorTheme {
                val state by viewModel.uiState.collectAsState()
                val wantHdrWindow = state.hasActivePhoto &&
                    !state.isLoading &&
                    state.metadata?.isHdr == true &&
                    state.isHdrPreviewEnabled

                LaunchedEffect(wantHdrWindow) {
                    window.colorMode = if (wantHdrWindow) {
                        ActivityInfo.COLOR_MODE_HDR
                    } else {
                        ActivityInfo.COLOR_MODE_WIDE_COLOR_GAMUT
                    }
                }

                LaunchedEffect(initialUri) {
                    if (initialUri != null && !state.hasActivePhoto) {
                        viewModel.openPhoto(initialUri)
                    }
                }

                val openDocLauncher = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocument(),
                ) { uri ->
                    if (uri != null) {
                        runCatching {
                            contentResolver.takePersistableUriPermission(
                                uri,
                                Intent.FLAG_GRANT_READ_URI_PERMISSION,
                            )
                        }
                        viewModel.openPhoto(uri)
                    }
                }

                val galleryLauncher = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.PickVisualMedia(),
                ) { uri ->
                    if (uri != null) {
                        viewModel.openPhoto(uri)
                    }
                }

                val cubeLutLauncher = rememberLauncherForActivityResult(
                    contract = ActivityResultContracts.OpenDocument(),
                ) { uri ->
                    if (uri != null) {
                        viewModel.importCubeLut(uri)
                    }
                }

                if (state.hasActivePhoto) {
                    BackHandler {
                        viewModel.closeEditor()
                    }
                    EditorScreen(
                        state = state,
                        viewModel = viewModel,
                        onBack = { viewModel.closeEditor() },
                        onPickCubeLut = {
                            cubeLutLauncher.launch(arrayOf("*/*"))
                        },
                        onShareExported = {
                            val uri = state.exportState.exportedUri ?: return@EditorScreen
                            val shareIntent = Intent(Intent.ACTION_SEND).apply {
                                type = "image/jpeg"
                                putExtra(Intent.EXTRA_STREAM, uri)
                                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                            }
                            startActivity(Intent.createChooser(shareIntent, "分享照片"))
                        },
                        onViewExported = {
                            val uri = state.exportState.exportedUri ?: return@EditorScreen
                            val viewIntent = Intent(Intent.ACTION_VIEW).apply {
                                setDataAndType(uri, "image/jpeg")
                                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                            }
                            runCatching { startActivity(viewIntent) }
                        },
                    )
                } else {
                    HomeScreen(
                        recentEdits = state.recentEdits,
                        totalMetadataBytes = state.totalMetadataBytes,
                        onPickDocument = {
                            openDocLauncher.launch(
                                arrayOf(
                                    "image/*",
                                    "image/heif",
                                    "image/heic",
                                    "application/octet-stream",
                                )
                            )
                        },
                        onPickGallery = {
                            galleryLauncher.launch(
                                PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly)
                            )
                        },
                        onOpenRecent = { item ->
                            runCatching {
                                viewModel.openPhoto(Uri.parse(item.record.sourceUri))
                            }
                        },
                        onDeleteRecent = viewModel::deleteRecentRecord,
                    )
                }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        val uri = extractIncomingUri(intent)
        if (uri != null) {
            viewModel.openPhoto(uri)
        }
    }

    private fun extractIncomingUri(intent: Intent?): Uri? {
        if (intent == null) return null
        return when (intent.action) {
            Intent.ACTION_EDIT, Intent.ACTION_VIEW -> intent.data
            Intent.ACTION_SEND -> {
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                    intent.getParcelableExtra(Intent.EXTRA_STREAM, Uri::class.java)
                } else {
                    @Suppress("DEPRECATION")
                    intent.getParcelableExtra(Intent.EXTRA_STREAM)
                }
            }
            else -> null
        }
    }
}
