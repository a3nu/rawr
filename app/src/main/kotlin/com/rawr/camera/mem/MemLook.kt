package com.rawr.camera.mem

import com.rawr.camera.i18n.tr
import com.rawr.camera.model.RenderProfileQuickState
import com.rawr.camera.model.RenderProfileSelection

private const val SAVED_PREFIX = "saved_look_"

internal val RenderProfileQuickState.memLookKey: String
    get() = if (look != null && activeLookId != null) RenderProfileSelection.SavedLook(activeLookId).key else selectedId.key

private val MemSlot.isRextone: Boolean get() = lookKey.startsWith(SAVED_PREFIX)
private val MemSlot.libraryId: String get() = lookKey.removePrefix(SAVED_PREFIX)

internal fun MemSlot.sameLookEngine(looks: RenderProfileQuickState): Boolean = isRextone == (looks.look != null)

internal fun MemSlot.lookSelection(looks: RenderProfileQuickState): RenderProfileSelection? {
    if (!sameLookEngine(looks)) return null
    if (!isRextone) return looks.options.firstOrNull { it.id.key == lookKey }?.id
    if (looks.looks.none { it.id == libraryId }) return null
    val knownLuts = looks.options.mapNotNull { (it.id as? RenderProfileSelection.Imported)?.profileId }
    if (lookOverride?.missingLutIds(knownLuts)?.isNotEmpty() == true) return null
    return lookOverride?.let { RenderProfileSelection.RecallLook(libraryId, it) }
        ?: RenderProfileSelection.SavedLook(libraryId)
}

internal fun MemSlot.lookMatches(looks: RenderProfileQuickState): Boolean =
    lookKey == looks.memLookKey && sameLookEngine(looks) &&
        (!isRextone || if (lookOverride != null) lookOverride == looks.look else !looks.lookModified)

internal fun MemSlot.lookNote(looks: RenderProfileQuickState): String? = when {
    !sameLookEngine(looks) -> if (isRextone) tr("Look requires Rextone Engine") else tr("Look requires Rextone Engine off")
    lookSelection(looks) == null && !lookMatches(looks) -> tr("Look not found")
    else -> null
}

internal fun MemSlot.lookLabel(looks: RenderProfileQuickState): String {
    val name = if (isRextone) looks.looks.firstOrNull { it.id == libraryId }?.name
        ?: tr("Rextone look") else looks.options.firstOrNull { it.id.key == lookKey }?.label ?: "—"
    return if (lookOverride != null) "$name *" else name
}
