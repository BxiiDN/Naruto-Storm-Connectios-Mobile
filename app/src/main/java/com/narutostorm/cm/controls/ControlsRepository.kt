package com.narutostorm.cm.controls

import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.JsonStore
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.UiMessages
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import java.io.File
import java.util.UUID

class ControlsRepository(paths: AppPaths, private val messages: UiMessages) {
    val file = File(paths.config, "controls.json")
    private val store = JsonStore(file, ControlsConfig.serializer()) { defaultConfig() }
    private val _config = MutableStateFlow(sanitize(store.load()))
    val config: StateFlow<ControlsConfig> = _config

    val active: TouchLayout get() = _config.value.let { c -> c.layouts.first { it.id == c.activeLayoutId } }

    fun setActive(id: String) = update { it.copy(activeLayoutId = id) }

    fun updateLayout(layout: TouchLayout) = update { c ->
        c.copy(layouts = c.layouts.map { if (it.id == layout.id) layout.copy(controls = layout.controls.map(TouchControl::clamped)) else it })
    }

    fun updateControl(layoutId: String, control: TouchControl) = update { c ->
        c.copy(layouts = c.layouts.map { l ->
            if (l.id != layoutId) l else l.copy(controls = l.controls.map { if (it.id == control.id) control.clamped() else it })
        })
    }

    fun addControl(layoutId: String, type: ControlType): TouchControl {
        val input = VirtualInput.forType.getValue(type).first()
        val ctl = TouchControl("c-" + UUID.randomUUID().toString().take(8), type, input, input.short, 0.5f, 0.5f)
        update { c -> c.copy(layouts = c.layouts.map { if (it.id == layoutId) it.copy(controls = it.controls + ctl) else it }) }
        return ctl
    }

    fun removeControl(layoutId: String, controlId: String) = update { c ->
        c.copy(layouts = c.layouts.map { if (it.id == layoutId) it.copy(controls = it.controls.filterNot { x -> x.id == controlId }) else it })
    }

    fun duplicate(id: String, newName: String): TouchLayout {
        val src = _config.value.layouts.first { it.id == id }
        val copy = src.copy(id = "layout-" + UUID.randomUUID().toString().take(8), name = newName.take(40), builtIn = false)
        update { it.copy(layouts = it.layouts + copy, activeLayoutId = copy.id) }
        return copy
    }

    fun rename(id: String, name: String) = update { c ->
        c.copy(layouts = c.layouts.map { if (it.id == id) it.copy(name = name.take(40).ifBlank { it.name }) else it })
    }

    fun delete(id: String): Boolean {
        val c = _config.value
        if (c.layouts.size <= 1) return false
        update {
            val rest = it.layouts.filterNot { l -> l.id == id }
            it.copy(layouts = rest, activeLayoutId = if (it.activeLayoutId == id) rest.first().id else it.activeLayoutId)
        }
        return true
    }

    /** Reset layout ke bawaan (untuk layout bawaan) atau ke profil Storm awal (untuk layout kustom). */
    fun reset(id: String) {
        val def = DefaultLayouts.defaults().firstOrNull { it.id == id } ?: DefaultLayouts.storm()
        update { c -> c.copy(layouts = c.layouts.map { if (it.id == id) def.copy(id = it.id, name = it.name, builtIn = it.builtIn) else it }) }
    }

    fun restoreAllDefaults() = update { defaultConfig() }

    fun exportJson(id: String): String = exportOf(_config.value.layouts.first { it.id == id })

    /** Impor layout; mengembalikan layout baru atau melempar IllegalArgumentException dengan pesan jelas. */
    fun importJson(text: String): TouchLayout {
        val l = parseImport(text)
        update { it.copy(layouts = it.layouts + l, activeLayoutId = l.id) }
        return l
    }

    private fun update(f: (ControlsConfig) -> ControlsConfig) {
        val n = sanitize(f(_config.value))
        _config.value = n
        try {
            store.save(n)
        } catch (e: Exception) {
            messages.post("Layout gagal disimpan: ${StorageErrors.friendly(e)}")
        }
    }

    companion object {
        fun defaultConfig() = ControlsConfig(DefaultLayouts.defaults(), DefaultLayouts.STORM_ID)

        /** Validasi file layout impor (murni, diuji unit). Layout hasil selalu baru, non-bawaan, dan belum diverifikasi. */
        fun parseImport(text: String): TouchLayout {
            val parsed = try {
                AppJson.decodeFromString(LayoutExport.serializer(), text)
            } catch (e: Exception) {
                throw IllegalArgumentException("File bukan layout NarutoStorm CM yang valid (${e.message?.take(120)})")
            }
            require(parsed.format == LayoutExport.FORMAT) { "Format tidak dikenal: ${parsed.format}" }
            require(parsed.version <= 1) { "Versi layout ${parsed.version} lebih baru dari aplikasi ini" }
            require(parsed.layout.controls.size in 1..64) { "Jumlah kontrol tidak wajar (${parsed.layout.controls.size})" }
            val ids = parsed.layout.controls.map { it.id }
            require(ids.toSet().size == ids.size) { "ID kontrol duplikat" }
            return parsed.layout.copy(
                id = "layout-" + UUID.randomUUID().toString().take(8),
                name = (parsed.layout.name.take(34) + " (impor)"),
                builtIn = false,
                verified = false,
                controls = parsed.layout.controls.map(TouchControl::clamped),
            )
        }

        fun exportOf(layout: TouchLayout): String = AppJson.encodeToString(LayoutExport.serializer(), LayoutExport(layout = layout))

        fun sanitize(c: ControlsConfig): ControlsConfig {
            val layouts = c.layouts.ifEmpty { DefaultLayouts.defaults() }
            val active = if (layouts.any { it.id == c.activeLayoutId }) c.activeLayoutId else layouts.first().id
            return ControlsConfig(layouts, active)
        }
    }
}
