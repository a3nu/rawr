package com.rawr.camera.settings.ui

import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.*
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import com.rawr.camera.settings.model.*

@Composable
internal fun CompositionCropGroup(crop: CompositionCrop, onChange: (CompositionCrop) -> Unit) {
    // -1 = add a new preset; null = no dialog.
    var editing by remember { mutableStateOf<Int?>(null) }
    SettingsGroup(title = "Composition crop", description = "Non-destructive photo framelines. The full RAW is retained.") {
        SettingsSwitchRow("Enable composition crops", crop.enabled, testTag = lensEditorTag("composition_enabled")) {
            onChange(crop.copy(enabled = it))
        }
        if (crop.enabled) {
            crop.presets.forEachIndexed { index, preset ->
                SettingDivider()
                SettingsRow("Preset ${index + 1}", "${preset.label} · ${formatCompositionFactor(preset.factor100)}×",
                    testTag = lensEditorTag("composition_preset_$index"), onClick = { editing = index })
            }
            SettingDivider()
            SettingsRow("Add crop preset", "${crop.presets.size}/3", enabled = crop.presets.size < 3,
                testTag = lensEditorTag("composition_add"), onClick = { editing = -1 })
            SettingDivider()
            DropdownChoiceRow("Frameline style", crop.style, FramelineStyle.entries, { it.name },
                testTag = lensEditorTag("composition_style")) { onChange(crop.copy(style = it)) }
            SettingDivider()
            DropdownChoiceRow("Frameline colour", crop.colour, FramelineColour.entries, { it.name },
                testTag = lensEditorTag("composition_colour")) { onChange(crop.copy(colour = it)) }
            SettingDivider()
            DropdownChoiceRow("Frameline thickness", crop.thickness, FramelineThickness.entries, { it.name },
                testTag = lensEditorTag("composition_thickness")) { onChange(crop.copy(thickness = it)) }
            SettingDivider()
            DropdownChoiceRow("Outside dimming", crop.dimPercent, (0..100 step 5).toList(), { "$it%" },
                testTag = lensEditorTag("composition_dimming")) { onChange(crop.copy(dimPercent = it)) }
        }
    }
    editing?.let { index ->
        val existing = crop.presets.getOrNull(index)
        var label by remember(index) { mutableStateOf(existing?.label.orEmpty()) }
        var factor by remember(index) { mutableStateOf(formatCompositionFactor(existing?.factor100 ?: 150)) }
        val parsed = parseCompositionFactor(factor)
        fun move(to: Int) {
            if (existing == null || to !in crop.presets.indices) return
            val next = crop.presets.toMutableList().apply { add(to, removeAt(index)) }
            onChange(crop.copy(presets = next))
            editing = null
        }
        AlertDialog(
            onDismissRequest = { editing = null },
            title = { Text(if (existing == null) "Add composition" else "Edit composition") },
            text = {
                Column {
                    OutlinedTextField(label, { label = it }, label = { Text("Alternate lens label") },
                        singleLine = true, isError = label.isBlank() || label.length > 12,
                        modifier = Modifier.fillMaxWidth().testTag(lensEditorTag("composition_label")))
                    OutlinedTextField(factor, { factor = it }, label = { Text("Crop factor (1.10–2.00)") },
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Decimal), singleLine = true,
                        isError = parsed == null,
                        modifier = Modifier.fillMaxWidth().padding(top = 8.dp).testTag(lensEditorTag("composition_factor")))
                    if (existing != null) {
                        TextButton(onClick = { move(index - 1) }, enabled = index > 0,
                            modifier = Modifier.testTag(lensEditorTag("composition_move_up"))) { Text("Move earlier") }
                        TextButton(onClick = { move(index + 1) }, enabled = index < crop.presets.lastIndex,
                            modifier = Modifier.testTag(lensEditorTag("composition_move_down"))) { Text("Move later") }
                        TextButton(onClick = {
                            val next = crop.presets.filterIndexed { i, _ -> i != index }
                            onChange(crop.copy(presets = next, enabled = crop.enabled && next.isNotEmpty()))
                            editing = null
                        }, modifier = Modifier.testTag(lensEditorTag("composition_remove"))) { Text("Remove preset") }
                    }
                }
            },
            confirmButton = {
                TextButton(enabled = parsed != null && label.isNotBlank() && label.length <= 12,
                    modifier = Modifier.testTag(lensEditorTag("composition_save")), onClick = {
                        val preset = CompositionPreset(requireNotNull(parsed), label.trim())
                        val next = crop.presets.toMutableList()
                        if (existing == null) next.add(preset) else next[index] = preset
                        onChange(crop.copy(presets = next))
                        editing = null
                    }) { Text("Save") }
            },
            dismissButton = { TextButton(onClick = { editing = null }, modifier = Modifier.testTag(lensEditorTag("composition_cancel"))) { Text("Cancel") } }
        )
    }
}
