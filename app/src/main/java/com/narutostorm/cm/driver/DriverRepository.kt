package com.narutostorm.cm.driver

import android.content.Context
import android.net.Uri
import android.os.Build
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
import kotlinx.serialization.Serializable
import java.io.File
import java.util.zip.ZipFile

@Serializable
data class InstalledDriver(
    val id: String,
    val meta: DriverMeta,
    val validation: DriverValidation,
    val installedAt: Long,
    val sourceFile: String,
    val sizeBytes: Long,
    /** Versi aturan validasi yang menghasilkan [validation]; lebih lama dari sekarang → divalidasi ulang. */
    val validatorVersion: Int = 1,
)

@Serializable
data class DriverConfig(val activeId: String = DriverRepository.SYSTEM_ID)

data class DriversState(val installed: List<InstalledDriver> = emptyList(), val activeId: String = DriverRepository.SYSTEM_ID)

data class ImportOutcome(val validation: DriverValidation, val installed: InstalledDriver?, val sourceName: String)

/**
 * Driver Vulkan: bawaan sistem atau paket Turnip/adrenotools yang diimpor.
 * Paket disimpan di penyimpanan internal (syarat dlopen pada Android) dan dibuat hanya-baca.
 */
class DriverRepository(private val context: Context, private val paths: AppPaths) {
    private val store = JsonStore(File(paths.config, "drivers.json"), DriverConfig.serializer()) { DriverConfig() }
    private val _state = MutableStateFlow(DriversState())
    val state: StateFlow<DriversState> = _state

    fun dirOf(id: String) = File(paths.drivers, id)

    suspend fun reload() = withContext(Dispatchers.IO) {
        val installed = paths.drivers.listFiles { f -> f.isDirectory && !f.name.startsWith(".") }.orEmpty().mapNotNull { d ->
            runCatching { AppJson.decodeFromString(InstalledDriver.serializer(), File(d, "installed.json").readText()) }
                .getOrNull()?.let { revalidateIfStale(d, it) }
        }.sortedByDescending { it.installedAt }
        val cfg = store.load()
        val active = if (cfg.activeId == SYSTEM_ID || installed.any { it.id == cfg.activeId }) cfg.activeId else SYSTEM_ID
        _state.value = DriversState(installed, active)
    }

    suspend fun setActive(id: String) = withContext(Dispatchers.IO) {
        store.save(DriverConfig(id))
        _state.value = _state.value.copy(activeId = id)
    }

    fun active(): InstalledDriver? = _state.value.installed.firstOrNull { it.id == _state.value.activeId }

    suspend fun delete(id: String) = withContext(Dispatchers.IO) {
        val d = dirOf(id)
        d.walkTopDown().forEach { it.setWritable(true, true) }
        d.deleteRecursively()
        if (_state.value.activeId == id) store.save(DriverConfig(SYSTEM_ID))
        reload()
    }

    /** Driver yang dipasang dengan aturan validasi lama divalidasi ulang dari file yang sudah terpasang. */
    private fun revalidateIfStale(dir: File, d: InstalledDriver): InstalledDriver {
        if (d.validatorVersion >= DriverPackageValidator.VERSION) return d
        return runCatching {
            val files = dir.listFiles { f -> f.isFile && f.name != "installed.json" }.orEmpty().associateBy { it.name }
            val contents = object : PackageContents {
                override val files = files.mapValues { it.value.length() }
                override fun read(path: String, maxBytes: Int): ByteArray {
                    val f = files[path] ?: throw StorageException("$path tidak ada")
                    if (f.length() > maxBytes) throw StorageException("$path terlalu besar")
                    return f.readBytes()
                }
            }
            val v = DriverPackageValidator.validate(contents, Build.VERSION.SDK_INT, ::systemLibExists)
            if (!v.isValid) return d
            val updated = d.copy(validation = v, validatorVersion = DriverPackageValidator.VERSION)
            val json = File(dir, "installed.json")
            json.setWritable(true, true)
            try {
                AtomicFiles.writeText(json, AppJson.encodeToString(InstalledDriver.serializer(), updated))
            } finally {
                json.setWritable(false, false)
            }
            AppLog.i("Driver", "Validasi ulang: ${d.meta.name}")
            updated
        }.getOrElse { e ->
            AppLog.w("Driver", "Validasi ulang ${d.id} gagal: ${e.message}")
            d
        }
    }

    private fun systemLibExists(name: String): Boolean =
        listOf("/system/lib64", "/vendor/lib64", "/system_ext/lib64", "/apex/com.android.runtime/lib64/bionic", "/apex/com.android.vndk.current/lib64")
            .any { File(it, name).exists() }

    /** Validasi lalu pasang paket. Paket tidak valid tidak dipasang, tetapi laporan validasinya dikembalikan. */
    suspend fun import(uri: Uri): ImportOutcome = withContext(Dispatchers.IO) {
        val um = context.uriMeta(uri)
        val tmp = File(paths.cacheImport, "driver-${System.nanoTime()}.zip")
        var staging: File? = null
        try {
            if (um.size > 0) StorageErrors.ensureSpace(paths.cacheImport, um.size)
            context.contentResolver.openInputStream(uri)?.use { ZipUtil.copyStream(it, tmp, 1024L * 1024 * 1024) }
                ?: throw StorageException("Paket tidak dapat dibuka")
            val type = tmp.inputStream().use { s -> ByteArray(8).also { s.read(it) } }.let(ZipUtil::detectType)
            if (type != ArchiveType.ZIP) throw StorageException("Paket driver harus ZIP (terdeteksi: ${type.label}).")
            val insp = ZipUtil.inspect(tmp, maxEntries = 500)
            if (insp.unsafePaths.isNotEmpty()) throw StorageException("Paket ditolak: path tidak aman (${insp.unsafePaths.first()})")
            val validation = ZipFile(tmp).use { zf ->
                val contents = object : PackageContents {
                    override val files = insp.items.filter { !it.isDirectory }.associate { it.path to it.size }
                    override fun read(path: String, maxBytes: Int): ByteArray {
                        val e = zf.entries().asSequence().first { ZipUtil.safePath(it.name) == path }
                        if (e.size > maxBytes) throw StorageException("$path terlalu besar")
                        return zf.getInputStream(e).use { it.readBytes() }
                    }
                }
                DriverPackageValidator.validate(contents, Build.VERSION.SDK_INT, ::systemLibExists)
            }
            val meta = validation.meta
            if (!validation.isValid || meta == null) {
                AppLog.w("Driver", "Paket ditolak: ${validation.issues.filter { it.level == IssueLevel.ERROR }.joinToString { it.message }}")
                return@withContext ImportOutcome(validation, null, um.name)
            }
            val keep = validation.libraries.map { it.name }.toSet() + "meta.json"
            val size = insp.items.filter { it.path.removePrefix(validation.rootPrefix) in keep }.sumOf { it.size }
            StorageErrors.ensureSpace(paths.drivers, size)
            val id = safeName("${meta.vendor}-${meta.name}-${meta.driverVersion}", 48) + "-" +
                Integer.toHexString((um.name + um.size + System.currentTimeMillis()).hashCode())
            val st = File(paths.drivers, ".$id.part").also { it.deleteRecursively() }
            staging = st
            ZipUtil.extract(tmp, st, { p -> p.removePrefix(validation.rootPrefix).takeIf { p.startsWith(validation.rootPrefix) && it in keep } })
            val inst = InstalledDriver(id, meta, validation, System.currentTimeMillis(), um.name, size, DriverPackageValidator.VERSION)
            AtomicFiles.writeText(File(st, "installed.json"), AppJson.encodeToString(InstalledDriver.serializer(), inst))
            st.walkTopDown().filter { it.isFile }.forEach { it.setWritable(false, false); it.setReadable(true, true) }
            val dest = dirOf(id)
            if (!st.renameTo(dest)) throw StorageException("Gagal memasang driver")
            staging = null
            AppLog.i("Driver", "Driver dipasang: ${meta.name} ${meta.driverVersion}")
            reload()
            ImportOutcome(validation, inst, um.name)
        } catch (e: Exception) {
            throw if (e is StorageException) e else StorageException(StorageErrors.friendly(e), e)
        } finally {
            tmp.delete()
            staging?.let { s -> s.walkTopDown().forEach { it.setWritable(true, true) }; s.deleteRecursively() }
        }
    }

    companion object {
        const val SYSTEM_ID = "system"
        const val SYSTEM_NAME = "Driver sistem (bawaan perangkat)"
    }
}
