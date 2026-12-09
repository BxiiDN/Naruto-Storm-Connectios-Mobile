package com.narutostorm.cm.mods

import kotlinx.serialization.Serializable

@Serializable
data class ModFile(val path: String, val size: Long)

@Serializable
data class ModMeta(
    val id: String,
    val name: String,
    val version: String? = null,
    val author: String? = null,
    val description: String? = null,
    val sourceFile: String,
    val importedAt: Long,
    val fileCount: Int,
    val totalBytes: Long,
    val files: List<ModFile>,
    /** File executable/DLL/script dalam paket: disimpan, TIDAK PERNAH dijalankan launcher. */
    val blockedExecutables: List<String> = emptyList(),
    val strippedRoot: String? = null,
    val metadataSource: String,
)

@Serializable
data class ModState(val id: String, val enabled: Boolean)

/** Urutan list = urutan pemuatan; mod yang lebih akhir menang saat konflik path. */
@Serializable
data class ModsConfig(val order: List<ModState> = emptyList())

data class ModConflict(val path: String, val modIds: List<String>, val winnerId: String)

object ModRules {
    val BLOCKED_EXTENSIONS = setOf("exe", "dll", "asi", "bat", "cmd", "ps1", "vbs", "sh", "so", "jar", "com", "scr", "msi", "apk", "dex")
    val METADATA_NAMES = listOf("mod.json", "modinfo.json", "nscm_mod.json")

    fun isBlocked(path: String): Boolean = path.substringAfterLast('.', "").lowercase() in BLOCKED_EXTENSIONS

    fun normalize(path: String): String = path.replace('\\', '/').trimStart('/').lowercase()

    /**
     * Konflik path di antara mod AKTIF. [enabledInOrder] = (id, daftar path) sesuai urutan pemuatan.
     * Pemenang adalah mod terakhir dalam urutan.
     */
    fun conflicts(enabledInOrder: List<Pair<String, List<String>>>): List<ModConflict> {
        val owners = LinkedHashMap<String, MutableList<String>>()
        for ((id, paths) in enabledInOrder) {
            for (p in paths.map(::normalize).toSet()) owners.getOrPut(p) { ArrayList() } += id
        }
        return owners.filter { it.value.size > 1 }.map { (p, ids) -> ModConflict(p, ids, ids.last()) }.sortedBy { it.path }
    }

    /** Menentukan folder akar mod dari lokasi file metadata (mis. "MyMod/mod.json" -> "MyMod/"). */
    fun findMetadata(paths: List<String>): String? {
        val candidates = paths.filter { p ->
            val name = p.substringAfterLast('/').lowercase()
            name in METADATA_NAMES && p.count { it == '/' } <= 1
        }
        return candidates.minByOrNull { it.count { c -> c == '/' } }
    }
}
