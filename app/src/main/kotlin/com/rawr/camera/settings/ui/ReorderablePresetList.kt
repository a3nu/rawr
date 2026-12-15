package com.rawr.camera.settings.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.CustomAccessibilityAction
import androidx.compose.ui.semantics.customActions
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import com.rawr.camera.i18n.tr
import com.rawr.camera.ui.icons.Icons
import com.rawr.camera.ui.icons.rounded.DeleteOutline
import com.rawr.camera.ui.icons.rounded.DragHandle
import sh.calvin.reorderable.ReorderableColumn

/** Shared list management for composition and aspect ratio presets. */
@Composable
internal fun <T : Any> ReorderablePresetList(
    presets: List<T>,
    title: (T) -> String,
    subtitle: (T) -> String? = { null },
    isEnabled: (T) -> Boolean,
    rowTag: (Int) -> String,
    onMove: (Int, Int) -> Unit,
    onEnabledChange: (Int, Boolean) -> Unit,
    onEdit: (Int) -> Unit,
    onDelete: (Int) -> Unit
) {
    val haptics = LocalSettingsHaptics.current
    var deleteIndex by remember { mutableStateOf<Int?>(null) }

    ReorderableColumn(
        list = presets,
        onSettle = onMove,
        onMove = { haptics.detent() }
    ) { index, preset, isDragging ->
        ReorderableItem {
            Surface(
                color = if (isDragging)
                    MaterialTheme.colorScheme.surfaceContainerHighest
                else MaterialTheme.colorScheme.surfaceContainerLow,
                shadowElevation = if (isDragging) 6.dp else 0.dp
            ) {
                Column {
                    if (index > 0) SettingDivider()
                    Row(
                        modifier = Modifier.fillMaxWidth()
                            .heightIn(min = SettingsRowMinHeight),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        val name = title(preset)
                        val enabled = isEnabled(preset)
                        val tag = rowTag(index)

                        IconButton(
                            onClick = {},
                            modifier = Modifier.draggableHandle()
                                .testTag("${tag}_reorder")
                                .semantics {
                                    customActions = buildList {
                                        if (index > 0)
                                            add(CustomAccessibilityAction("Move up") {
                                                onMove(index, index - 1)
                                                true
                                            })
                                        if (index < presets.lastIndex)
                                            add(CustomAccessibilityAction("Move down") {
                                                onMove(index, index + 1)
                                                true
                                            })
                                    }
                                }
                        ) {
                            Icon(Icons.Rounded.DragHandle,
                                contentDescription = "Reorder $name")
                        }

                        Checkbox(
                            checked = enabled,
                            onCheckedChange = { onEnabledChange(index, it) },
                            modifier = Modifier.testTag("${tag}_enable")
                        )

                        Column(
                            Modifier.weight(1f)
                                .testTag(tag)
                                .clickable { onEdit(index) }
                                .padding(
                                    vertical = SettingsRowVerticalPadding,
                                    horizontal = 8.dp
                                ),
                            verticalArrangement = Arrangement.spacedBy(2.dp)
                        ) {
                            Text(
                                name,
                                style = MaterialTheme.typography.bodyLarge,
                                color = if (enabled)
                                    MaterialTheme.colorScheme.onSurface
                                else MaterialTheme.colorScheme.onSurface.copy(alpha = .5f)
                            )
                            subtitle(preset)?.let { detail ->
                                Text(
                                    detail,
                                    style = MaterialTheme.typography.bodySmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                                    maxLines = 2,
                                    overflow = TextOverflow.Ellipsis
                                )
                            }
                        }

                        IconButton(
                            onClick = { deleteIndex = index },
                            modifier = Modifier.testTag("${tag}_delete")
                        ) {
                            Icon(Icons.Rounded.DeleteOutline,
                                contentDescription = "Delete $name")
                        }
                    }
                }
            }
        }
    }

    deleteIndex?.let { index ->
        presets.getOrNull(index)?.let { preset ->
            AlertDialog(
                onDismissRequest = { deleteIndex = null },
                title = { Text(tr("Delete preset?")) },
                text = { Text(title(preset)) },
                confirmButton = {
                    TextButton(onClick = {
                        onDelete(index)
                        deleteIndex = null
                    }) { Text(tr("Delete")) }
                },
                dismissButton = {
                    TextButton(onClick = {
                        deleteIndex = null
                    }) { Text(tr("Cancel")) }
                }
            )
        }
    }
}
