package com.sonyheif.editor.ui.editor

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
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
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import com.sonyheif.editor.model.HistoryStep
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
    val colors = MaterialTheme.colorScheme
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        containerColor = colors.surfaceContainerLow,
        contentColor = colors.onSurface,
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
                    Text("操作历史记录", style = MaterialTheme.typography.titleLarge, color = colors.onSurface)
                    Text(
                        text = "仅存储轻量参数快照 · 可回溯至任意步骤",
                        style = MaterialTheme.typography.labelSmall,
                        color = colors.onSurfaceVariant,
                    )
                }
                TextButton(onClick = onResetAll) {
                    Text("恢复原图", color = colors.error)
                }
            }

            Spacer(Modifier.height(12.dp))

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                FilledTonalButton(
                    onClick = onCopyRecipe,
                    modifier = Modifier.weight(1f),
                    shape = CircleShape,
                    colors = ButtonDefaults.filledTonalButtonColors(
                        containerColor = colors.surfaceContainerHigh,
                        contentColor = colors.onSurface,
                    ),
                ) {
                    Text("复制调色配方", style = MaterialTheme.typography.labelMedium)
                }
                FilledTonalButton(
                    onClick = onPasteRecipe,
                    enabled = hasCopiedRecipe,
                    modifier = Modifier.weight(1f),
                    shape = CircleShape,
                    colors = ButtonDefaults.filledTonalButtonColors(
                        containerColor = colors.primaryContainer,
                        contentColor = colors.onPrimaryContainer,
                    ),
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
                    Surface(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(14.dp))
                            .clickable { onJumpToStep(index) },
                        shape = RoundedCornerShape(14.dp),
                        color = if (isActive) colors.primaryContainer else colors.surfaceContainer,
                        border = BorderStroke(
                            1.dp,
                            if (isActive) colors.primary else Color.Transparent,
                        ),
                    ) {
                        Row(
                            modifier = Modifier.padding(horizontal = 14.dp, vertical = 11.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Box(
                                modifier = Modifier
                                    .width(8.dp)
                                    .height(8.dp)
                                    .clip(CircleShape)
                                    .background(
                                        when {
                                            isActive -> colors.primary
                                            isFuture -> colors.onSurfaceVariant.copy(alpha = 0.35f)
                                            else -> colors.tertiary
                                        },
                                    ),
                            )
                            Spacer(Modifier.width(10.dp))
                            Text(
                                text = "${index + 1}. ${step.label}",
                                style = MaterialTheme.typography.titleSmall,
                                color = when {
                                    isActive -> colors.onPrimaryContainer
                                    isFuture -> colors.onSurfaceVariant
                                    else -> colors.onSurface
                                },
                                modifier = Modifier.weight(1f),
                            )
                            Text(
                                text = SimpleDateFormat("HH:mm:ss", Locale.getDefault()).format(Date(step.timestampMs)),
                                style = MaterialTheme.typography.labelSmall,
                                color = if (isActive) colors.onPrimaryContainer.copy(alpha = 0.8f) else colors.onSurfaceVariant,
                            )
                        }
                    }
                }
            }
        }
    }
}
