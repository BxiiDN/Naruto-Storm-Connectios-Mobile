package com.narutostorm.cm.mods

import android.content.Context
import android.net.Uri
import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.core.AppLog
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.ArchiveType
import com.narutostorm.cm.core.AtomicFiles
import com.narutostorm.cm.core.JsonStore
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.StorageException
import com.narutostorm.cm.core.ZipUtil
import com.narutostorm.cm.core.safeName
import com.narutostorm.cm.core.uriMeta
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.jsonObject
import java.io.File

data class ModEntry(val meta: ModMeta, val enabled: Boolean, val dir: File)

data class ModsState(val mods: List<ModEntry> = emptyList(), val conflicts: List<ModConflict> = emptyList())

/**
 * Pengelola mods: disimpan di files/mods/store (terpisah dari data game).
 * Aktivasi hanya menyimpan konfigurasi; penerapan ke game menunggu runtime.
 * Executable/DLL di dalam paket tidak pernah dijalankan.
 */
class ModRepository(private val context: Context, private val paths: AppPaths) {
    private val store = JsonStore(File(paths.modsRoot, "mods.json"), ModsConfig.serializer()) { ModsConfig() }
    private val _state = MutableStateFlow(ModsState())
    val state: StateFlow<ModsState> = _state
    private val _importProgress = MutableStateFlow<String?>(null)
    val importProgress: StateFlow<String?> = _importProgress

    suspend fun reload() = withContext(Dispatchers.IO) { publish(store.load()) }

    private fun loadMeta(dir: File): ModMeta? = runCatching {
        AppJson.decodeFromString(ModMeta.serializer(), File(dir, "meta.json").readText())
    }.getOrNull()

    private fun publish(cfg: ModsConfig) {
        val dirs = paths.modStore.listFiles { f -> f.isDirectory && !f.name.startsWith(".") }.orEmpty()
        val metas = dirs.mapNotNull { d -> loadMeta(d)?.let { it.id to (it to d) } }.toMap()
        // Sinkronkan config dengan isi folder (mod hilang dibuang, mod baru ditambahkan di akhir & nonaktif).
        val order = cfg.order.filter { it.id in metas } + metas.keys.filter { id -> cfg.order.none { it.id == id } }.map { ModState(it, false) }
        val entries = order.map { s -> metas.getValue(s.id).let { (m, d) -> ModEntry(m, s.enabled, d) } }
        val conflicts = ModRules.conflicts(entries.filter { it.enabled }.map { e -> e.meta.id to e.meta.files.map { it.path } })
        _state.value = ModsState(entries, conflicts)
        if (order != cfg.order) runCatching { store.save(ModsConfig(order)) }
    }

    private fun saveOrder(order: List<ModState>) {
        store.save(ModsConfig(order))
        publish(ModsConfig(order))
    }

    suspend fun setEnabled(id: String, enabled: Boolean) = withContext(Dispatchers.IO) {
        saveOrder(_state.value.mods.map { ModState(it.meta.id, if (it.meta.id == id) enabled else it.enabled) })
    }

    suspend fun move(id: String, delta: Int) = withContext(Dispatchers.IO) {
        val list = _state.value.mods.map { ModState(it.meta.id, it.enabled) }.toMutableList()
        val i = list.indexOfFirst { it.id == id }
        val j = (i + delta).coerceIn(0, list.lastIndex)
        if (i < 0 || i == j) return@withContext
        val item = list.removeAt(i)
        list.add(j, item)
        saveOrder(list)
    }

    suspend fun delete(id: String) = withContext(Dispatchers.IO) {
        _state.value.mods.firstOrNull { it.meta.id == id }?.dir?.deleteRecursively()
        saveOrder(_state.value.mods.filter { it.meta.id != id }.map { ModState(it.meta.id, it.enabled) })
    }

    /** Impor arsip mod (ZIP). Mengembalikan pesan hasil; melempar StorageException dengan pesan jelas. */
    suspend fun import(uri: Uri): String = withContext(Dispatchers.IO) {
        val meta = context.uriMeta(uri)
        val tmp = File(paths.cacheImport, "mod-${System.nanoTime()}.zip")
        var staging: File? = null
        try {
            _importProgress.value = "Menyalin ${meta.name}…"
            if (meta.size > 0) StorageErrors.ensureSpace(paths.cacheImport, meta.size)
            context.contentResolver.openInputStream(uri)?.use { ZipUtil.copyStream(it, tmp, 16L * 1024 * 1024 * 1024) }
                ?: throw StorageException("Arsip tidak dapat dibuka")
            val type = tmp.inputStream().use { s -> ByteArray(8).also { s.read(it) } }.let(ZipUtil::detectType)
            if (type != ArchiveType.ZIP) {
                throw StorageException("Format arsip ${type.label} belum didukung. Ekstrak di perangkat lain lalu kemas ulang sebagai ZIP.")
            }
            _importProgress.value = "Memeriksa isi arsip…"
            val insp = ZipUtil.inspect(tmp)
            if (insp.unsafePaths.isNotEmpty()) throw StorageException("Arsip ditolak: path tidak aman (${insp.unsafePaths.first()})")
            val files = insp.items.filter { !it.isDirectory }
            if (files.isEmpty()) throw StorageException("Arsip kosong")
            StorageErrors.ensureSpace(paths.modStore, insp.totalUncompressed)

            val allPaths = files.map { it.path }
            val metaPath = ModRules.findMetadata(allPaths)
            val root = metaPath?.substringBeforeLast('/', "")?.let { if (it.isEmpty()) "" else "$it/" } ?: ""
            var name = meta.name.substringBeforeLast('.')
            var version: String? = null
            var author: String? = null
            var desc: String? = null
            var metaSource = "nama file arsip"
            if (metaPath != null) {
                runCatching {
                    val obj = AppJson.parseToJsonElement(ZipUtil.readEntry(tmp, metaPath, 256 * 1024)!!.decodeToString()).jsonObject
                    fun s(k: String) = (obj[k] as? JsonPrimitive)?.takeIf { it.isString }?.content?.take(200)
                    s("name")?.let { name = it }
                    version = s("version")
                    author = s("author")
                    desc = s("description")?.take(1000)
                    metaSource = metaPath
                }.onFailure { metaSource = "nama file arsip ($metaPath tidak valid)" }
            }
            val modFiles = files.filter { it.path.startsWith(root) && it.path != metaPath }
                .map { ModFile(it.path.removePrefix(root), it.size) }
            val id = safeName(name, 32) + "-" + Integer.toHexString((meta.name + meta.size + System.currentTimeMillis()).hashCode())
            val st = File(paths.modStore, ".$id.part").also { it.deleteRecursively() }
            staging = st
            val filesDir = File(st, "files")
            _importProgress.value = "Mengekstrak ${modFiles.size} file…"
            val wanted = modFiles.map { it.path }.toSet()
            ZipUtil.extract(tmp, filesDir, { p -> p.removePrefix(root).takeIf { p.startsWith(root) && it in wanted } })
            // Pastikan tidak ada izin eksekusi pada file apa pun.
            filesDir.walkTopDown().filter { it.isFile }.forEach { it.setExecutable(false, false) }
            val m = ModMeta(
                id = id, name = name, version = version, author = author, description = desc,
                sourceFile = meta.name, importedAt = System.currentTimeMillis(), fileCount = modFiles.size,
                totalBytes = modFiles.sumOf { it.size }, files = modFiles,
                blockedExecutables = modFiles.map { it.path }.filter(ModRules::isBlocked),
                strippedRoot = root.ifEmpty { null }, metadataSource = metaSource,
            )
            AtomicFiles.writeText(File(st, "meta.json"), AppJson.encodeToString(ModMeta.serializer(), m))
            val dest = File(paths.modStore, id)
            if (!st.renameTo(dest)) throw StorageException("Gagal memasang mod")
            staging = null
            publish(store.load())
            AppLog.i("Mods", "Mod diimpor: $name (${modFiles.size} file)")
            buildString {
                append("Mod \"$name\" diimpor (${modFiles.size} file, nonaktif).")
                if (m.blockedExecutables.isNotEmpty()) append(" ${m.blockedExecutables.size} file executable/DLL disimpan tetapi tidak akan dijalankan.")
            }
        } catch (e: Exception) {
            AppLog.w("Mods", "Impor gagal", e)
            throw if (e is StorageException) e else StorageException(StorageErrors.friendly(e), e)
        } finally {
            tmp.delete()
            staging?.deleteRecursively()
            _importProgress.value = null
        }
    }

    fun enabledInOrder(): List<ModEntry> = _state.value.mods.filter { it.enabled }

    @Suppress("unused")
    private fun JsonObject.str(k: String) = (this[k] as? JsonPrimitive)?.content
}
