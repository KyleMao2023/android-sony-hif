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
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.model.HistoryStep
import com.sonyheif.editor.ui.theme.StudioColors
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun HistorySheet(
    steps: List<HistoryStep>,
    activeStepIndex: Int,
    hasCopiedRecipe: Boolean,
    onJumpToStep: (Int) -> Unit,
    onCopyRecipe: () -> Unit,
    onPasteRecipe: () -> Unit,
    onResetAll: () -> Unit,
    onDismiss: () -> Unit,
) {
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        containerColor = StudioColors.Surface,
        contentColor = StudioColors.TextPrimary,
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 20.dp)
                .padding(bottom = 28.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Column {
                    Text("操作历史记录", style = MaterialTheme.typography.titleLarge)
                    Text("仅存储轻量参数快照 · 可回溯至任意步骤", style = MaterialTheme.typography.labelSmall)
                }
                TextButton(onClick = onResetAll) {
                    Text("恢复原图", color = StudioColors.DangerRed)
                }
            }

            Spacer(Modifier.height(10.dp))

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                OutlinedButton(
                    onClick = onCopyRecipe,
                    modifier = Modifier.weight(1f),
                    colors = ButtonDefaults.outlinedButtonColors(contentColor = StudioColors.TextPrimary),
                ) {
                    Text("复制调色配方", style = MaterialTheme.typography.labelMedium)
                }
                OutlinedButton(
                    onClick = onPasteRecipe,
                    enabled = hasCopiedRecipe,
                    modifier = Modifier.weight(1f),
                    colors = ButtonDefaults.outlinedButtonColors(contentColor = StudioColors.Accent),
                ) {
                    Text("粘贴配方", style = MaterialTheme.typography.labelMedium)
                }
            }

            Spacer(Modifier.height(14.dp))

            LazyColumn(
                modifier = Modifier
                    .fillMaxWidth()
                    .heightIn(max = 320.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                itemsIndexed(steps, key = { _, s -> s.id }) { index, step ->
                    val isActive = index == activeStepIndex
                    val isFuture = index > activeStepIndex
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(10.dp))
                            .background(if (isActive) StudioColors.Accent.copy(alpha = 0.16f) else StudioColors.SurfaceElevated)
                            .border(
                                1.dp,
                                if (isActive) StudioColors.Accent else Color.Transparent,
                                RoundedCornerShape(10.dp),
                            )
                            .clickable { onJumpToStep(index) }
                            .padding(horizontal = 12.dp, vertical = 10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Box(
                            modifier = Modifier
                                .width(8.dp)
                                .height(8.dp)
                                .clip(CircleShape)
                                .background(
                                    when {
                                        isActive -> StudioColors.Accent
                                        isFuture -> StudioColors.TextSecondary.copy(alpha = 0.35f)
                                        else -> StudioColors.SuccessGreen
                                    }
                                ),
                        )
                        Spacer(Modifier.width(10.dp))
                        Text(
                            text = "${index + 1}. ${step.label}",
                            style = MaterialTheme.typography.titleMedium,
                            color = if (isFuture) StudioColors.TextSecondary else StudioColors.TextPrimary,
                            modifier = Modifier.weight(1f),
                        )
                        Text(
                            text = SimpleDateFormat("HH:mm:ss", Locale.getDefault()).format(Date(step.timestampMs)),
                            style = MaterialTheme.typography.labelSmall,
                        )
                    }
                }
            }
        }
    }
}
