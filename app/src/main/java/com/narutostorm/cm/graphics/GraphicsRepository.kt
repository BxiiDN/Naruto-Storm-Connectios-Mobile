package com.narutostorm.cm.graphics

import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.JsonStore
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.UiMessages
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import java.io.File

class GraphicsRepository(paths: AppPaths, private val messages: UiMessages) {
    private val store = JsonStore(File(paths.config, "graphics.json"), GraphicsSettings.serializer()) { GraphicsPresets.balanced }
    private val _settings = MutableStateFlow(store.load().normalized())
    val settings: StateFlow<GraphicsSettings> = _settings

    /** Perubahan manual satu opsi: preset menjadi Kustom kecuali nilainya cocok dengan preset. */
    fun edit(transform: (GraphicsSettings) -> GraphicsSettings) {
        val changed = transform(_settings.value).normalized()
        val p = changed.detectPreset()
        persist(changed.copy(preset = p))
    }

    fun applyPreset(p: GraphicsPreset) {
        if (p == GraphicsPreset.CUSTOM) persist(_settings.value.copy(preset = GraphicsPreset.CUSTOM))
        else persist(GraphicsPresets.forPreset(p, _settings.value))
    }

    fun restore(s: GraphicsSettings) = persist(s.normalized())

    private fun persist(s: GraphicsSettings) {
        _settings.value = s
        try {
            store.save(s)
        } catch (e: Exception) {
            messages.post("Pengaturan grafis gagal disimpan: ${StorageErrors.friendly(e)}")
        }
    }
}
