package com.narutostorm.cm.saves

import android.content.Context
import android.net.Uri
import com.narutostorm.cm.core.AppLog
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.ArchiveType
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.core.JsonStore
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.StorageException
import com.narutostorm.cm.core.ZipUtil
import com.narutostorm.cm.core.safeFileName
import com.narutostorm.cm.core.safeName
import com.narutostorm.cm.core.uriMeta
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.serialization.Serializable
import java.io.File
import java.security.MessageDigest
import java.util.UUID

@Serializable
data class SaveProfile(val id: String, val name: String, val createdAt: Long)

@Serializable
data class SavesConfig(val profiles: List<SaveProfile>, val activeId: String)

enum class SaveFormatStatus(val label: String) {
    UNVERIFIED("Belum diverifikasi"),
    EMPTY("File kosong"),
}

data class SaveFileInfo(val path: String, val size: Long, val modified: Long, val sha256: String, val status: SaveFormatStatus)

data class BackupInfo(val file: File, val profileId: String, val created: Long, val size: Long, val reason: String)

/**
 * Pengelola save di direktori milik launcher (files/saves/profiles/<id>), disiapkan untuk runtime.
 * Format save PC tidak dikonversi; semua file ditandai "Belum diverifikasi".
 * Setiap operasi yang mengganti/menghapus data membuat backup ZIP lebih dahulu.
 */
class SaveRepository(private val context: Context, private val paths: AppPaths) {
    private val store = JsonStore(File(paths.config, "saves.json"), SavesConfig.serializer()) { defaultConfig() }
    private val _config = MutableStateFlow(sanitize(store.load()))
    val config: StateFlow<SavesConfig> = _config
    private val _revision = MutableStateFlow(0)
    /** Bertambah setiap isi save/backup berubah (UI memuat ulang daftar). */
    val revision: StateFlow<Int> = _revision
    private val mutex = Mutex()

    val active: SaveProfile get() = _config.value.let { c -> c.profiles.first { it.id == c.activeId } }

    fun profileDir(id: String) = File(paths.saveProfiles, id).also { it.mkdirs() }
    fun runtimeSaveDir(): File = profileDir(active.id)
    private fun backupDir(id: String) = File(paths.saveBackups, id).also { it.mkdirs() }

    private fun defaultConfig(): SavesConfig {
        val p = SaveProfile("profil-1", "Profil 1", System.currentTimeMillis())
        return SavesConfig(listOf(p), p.id)
    }

    private fun sanitize(c: SavesConfig): SavesConfig {
        val list = c.profiles.ifEmpty { defaultConfig().profiles }
        return SavesConfig(list, if (list.any { it.id == c.activeId }) c.activeId else list.first().id)
    }

    private fun persist(c: SavesConfig) {
        val s = sanitize(c)
        store.save(s)
        _config.value = s
    }

    private fun bump() { _revision.value++ }

    suspend fun createProfile(name: String): SaveProfile = io {
        val p = SaveProfile("profil-" + UUID.randomUUID().toString().take(8), name.take(32).ifBlank { "Profil" }, System.currentTimeMillis())
        persist(_config.value.copy(profiles = _config.value.profiles + p, activeId = p.id))
        profileDir(p.id)
        p
    }

    suspend fun renameProfile(id: String, name: String) = io {
        persist(_config.value.copy(profiles = _config.value.profiles.map { if (it.id == id) it.copy(name = name.take(32).ifBlank { it.name }) else it }))
    }

    suspend fun setActive(id: String) = io { persist(_config.value.copy(activeId = id)) }

    /** Menghapus profil (backup dibuat lebih dahulu bila ada isinya). Profil terakhir tidak dapat dihapus. */
    suspend fun deleteProfile(id: String): String = io {
        if (_config.value.profiles.size <= 1) throw StorageException("Minimal harus ada satu profil.")
        val dir = profileDir(id)
        val backup = if (dir.walkTopDown().any { it.isFile }) backupInternal(id, "sebelum-hapus-profil") else null
        dir.deleteRecursively()
        persist(_config.value.copy(profiles = _config.value.profiles.filterNot { it.id == id }))
        bump()
        if (backup != null) "Profil dihapus. Backup: ${backup.name}" else "Profil dihapus."
    }

    suspend fun listFiles(id: String): List<SaveFileInfo> = io {
        val dir = profileDir(id)
        dir.walkTopDown().filter { it.isFile }.sortedBy { it.relativeTo(dir).path }.map { f ->
            SaveFileInfo(
                path = f.relativeTo(dir).invariantSeparatorsPath,
                size = f.length(),
                modified = f.lastModified(),
                sha256 = sha256(f).take(16),
                status = if (f.length() == 0L) SaveFormatStatus.EMPTY else SaveFormatStatus.UNVERIFIED,
            )
        }.toList()
    }

    suspend fun listBackups(id: String): List<BackupInfo> = io {
        backupDir(id).listFiles { f -> f.isFile && f.name.endsWith(".zip") }.orEmpty().map { f ->
            val reason = f.nameWithoutExtension.substringAfter("__", "manual")
            BackupInfo(f, id, f.lastModified(), f.length(), reason)
        }.sortedByDescending { it.created }
    }

    suspend fun createBackup(id: String, reason: String = "manual"): File = io { backupInternal(id, reason) }

    private fun backupInternal(id: String, reason: String): File {
        val src = profileDir(id)
        val size = src.walkTopDown().filter { it.isFile }.sumOf { it.length() }
        StorageErrors.ensureSpace(paths.saveBackups, size)
        val target = File(backupDir(id), "${Format.stamp()}__${safeName(reason, 24)}.zip")
        val tmp = File(target.parentFile, target.name + ".part")
        try {
            tmp.outputStream().use { ZipUtil.zipDirectory(src, it) }
            if (!tmp.renameTo(target)) throw StorageException("Backup gagal disimpan")
        } catch (e: Exception) {
            tmp.delete()
            throw StorageException("Backup gagal: ${StorageErrors.friendly(e)}", e)
        }
        AppLog.i("Saves", "Backup dibuat: ${target.name}")
        bump()
        return target
    }

    /** Impor file save (salinan). File yang sudah ada diganti setelah backup otomatis. */
    suspend fun importFiles(id: String, uris: List<Uri>): String = io {
        mutex.withLock {
            val dir = profileDir(id)
            val metas = uris.map { it to context.uriMeta(it) }
            val needed = metas.sumOf { maxOf(it.second.size, 0) }
            StorageErrors.ensureSpace(dir, needed)
            val overwrite = metas.any { File(dir, safeFileName(it.second.name)).exists() }
            val backup = if (overwrite) backupInternal(id, "sebelum-impor") else null
            var count = 0
            for ((uri, meta) in metas) {
                val target = File(dir, safeFileName(meta.name))
                val tmp = File(dir, ".${target.name}.part")
                try {
                    context.contentResolver.openInputStream(uri)?.use { ZipUtil.copyStream(it, tmp, 2L * 1024 * 1024 * 1024) }
                        ?: throw StorageException("Tidak dapat membuka ${meta.name}")
                    target.delete()
                    if (!tmp.renameTo(target)) throw StorageException("Gagal menyimpan ${meta.name}")
                    count++
                } finally {
                    tmp.delete()
                }
            }
            bump()
            buildString {
                append("$count file diimpor (format belum diverifikasi).")
                if (backup != null) append(" Backup sebelum penggantian: ${backup.name}")
            }
        }
    }

    /** Impor arsip ZIP berisi save; isi profil diganti setelah backup otomatis. */
    suspend fun importZip(id: String, uri: Uri): String = io {
        mutex.withLock {
            val tmpZip = File(paths.cacheImport, "save-import-${System.nanoTime()}.zip")
            try {
                context.contentResolver.openInputStream(uri)?.use { ZipUtil.copyStream(it, tmpZip, 4L * 1024 * 1024 * 1024) }
                    ?: throw StorageException("Arsip tidak dapat dibuka")
                val type = tmpZip.inputStream().use { s -> ByteArray(8).also { s.read(it) } }.let(ZipUtil::detectType)
                if (type != ArchiveType.ZIP) throw StorageException("Format ${type.label} tidak didukung; gunakan ZIP.")
                val insp = ZipUtil.inspect(tmpZip)
                if (insp.unsafePaths.isNotEmpty()) throw StorageException("Arsip berisi path tidak aman: ${insp.unsafePaths.first()}")
                StorageErrors.ensureSpace(paths.saveProfiles, insp.totalUncompressed)
                val dir = profileDir(id)
                val backup = if (dir.walkTopDown().any { it.isFile }) backupInternal(id, "sebelum-impor-zip") else null
                val staging = File(paths.saveProfiles, ".$id.staging")
                staging.deleteRecursively()
                ZipUtil.extract(tmpZip, staging, { it })
                swapDir(dir, staging)
                bump()
                "${insp.items.count { !it.isDirectory }} file diimpor dari ZIP (belum diverifikasi)." + (backup?.let { " Backup: ${it.name}" } ?: "")
            } finally {
                tmpZip.delete()
            }
        }
    }

    suspend fun exportProfile(id: String, out: Uri): String = io {
        val n = context.contentResolver.openOutputStream(out, "wt")?.use { ZipUtil.zipDirectory(profileDir(id), it) }
            ?: throw StorageException("Tujuan ekspor tidak dapat ditulis")
        "Ekspor selesai: $n file."
    }

    suspend fun exportBackup(backup: File, out: Uri): String = io {
        context.contentResolver.openOutputStream(out, "wt")?.use { os -> backup.inputStream().use { it.copyTo(os) } }
            ?: throw StorageException("Tujuan ekspor tidak dapat ditulis")
        "Backup diekspor."
    }

    /** Restore: backup kondisi sekarang, ekstrak ke staging, lalu tukar folder. */
    suspend fun restore(backup: BackupInfo): String = io {
        mutex.withLock {
            val dir = profileDir(backup.profileId)
            val pre = if (dir.walkTopDown().any { it.isFile }) backupInternal(backup.profileId, "sebelum-restore") else null
            val insp = ZipUtil.inspect(backup.file)
            StorageErrors.ensureSpace(paths.saveProfiles, insp.totalUncompressed)
            val staging = File(paths.saveProfiles, ".${backup.profileId}.staging")
            staging.deleteRecursively()
            try {
                ZipUtil.extract(backup.file, staging, { it })
            } catch (e: Exception) {
                staging.deleteRecursively()
                throw StorageException("Backup rusak, restore dibatalkan: ${StorageErrors.friendly(e)}", e)
            }
            swapDir(dir, staging)
            bump()
            "Restore selesai dari ${backup.file.name}." + (pre?.let { " Kondisi sebelumnya dicadangkan: ${it.name}" } ?: "")
        }
    }

    suspend fun deleteBackup(backup: BackupInfo) = io {
        backup.file.delete()
        bump()
    }

    suspend fun deleteFile(id: String, rel: String): String = io {
        mutex.withLock {
            val dir = profileDir(id).canonicalFile
            val f = File(dir, rel).canonicalFile
            if (!f.path.startsWith(dir.path + File.separator)) throw StorageException("Path tidak valid")
            val b = backupInternal(id, "sebelum-hapus-file")
            f.delete()
            bump()
            "File dihapus. Backup: ${b.name}"
        }
    }

    private fun swapDir(dir: File, staging: File) {
        val old = File(dir.parentFile, ".${dir.name}.old")
        old.deleteRecursively()
        if (dir.exists() && !dir.renameTo(old)) throw StorageException("Gagal mengganti isi profil")
        if (!staging.renameTo(dir)) {
            old.renameTo(dir)
            throw StorageException("Gagal memasang data hasil restore")
        }
        old.deleteRecursively()
    }

    private fun sha256(f: File): String {
        val md = MessageDigest.getInstance("SHA-256")
        f.inputStream().use { s ->
            val buf = ByteArray(64 * 1024)
            while (true) {
                val r = s.read(buf)
                if (r < 0) break
                md.update(buf, 0, r)
            }
        }
        return md.digest().joinToString("") { "%02x".format(it) }
    }

    private suspend fun <T> io(block: suspend () -> T): T = withContext(Dispatchers.IO) { block() }
}
