package com.narutostorm.cm.driver

import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.game.ByteArraySource
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.doubleOrNull
import kotlinx.serialization.json.jsonObject

/** meta.json paket driver adrenotools (lihat third_party/libadrenotools/tools/ADPKG.md). */
@Serializable
data class DriverMeta(
    val schemaVersion: Int,
    val name: String,
    val description: String? = null,
    val author: String,
    val packageVersion: String,
    val vendor: String,
    val driverVersion: String,
    val minApi: Int,
    val libraryName: String,
)

enum class IssueLevel { ERROR, WARNING, INFO }

@Serializable
data class ValidationIssue(val level: IssueLevel, val message: String)

@Serializable
data class LibraryReport(val name: String, val size: Long, val elf: ElfInfo? = null, val error: String? = null)

@Serializable
data class DriverValidation(
    val meta: DriverMeta? = null,
    val rootPrefix: String = "",
    val libraries: List<LibraryReport> = emptyList(),
    val issues: List<ValidationIssue> = emptyList(),
) {
    val isValid: Boolean get() = meta != null && issues.none { it.level == IssueLevel.ERROR }
}

/** Akses isi paket (dipisah agar validator dapat diuji tanpa file ZIP sungguhan). */
interface PackageContents {
    /** path -> ukuran (hanya file). */
    val files: Map<String, Long>
    fun read(path: String, maxBytes: Int): ByteArray
}

/**
 * Validasi paket driver Turnip/adrenotools: metadata, library ARM64, kebutuhan versi Android,
 * kelengkapan file, dan dependensi (DT_NEEDED). Tidak memuat atau menjalankan library apa pun.
 */
object DriverPackageValidator {
    /** Naikkan setiap kali aturan berubah; driver terpasang dengan versi lebih lama divalidasi ulang. 2: simbol HAL "HMI". */
    const val VERSION = 2

    /** Library sistem yang lazim tersedia untuk driver Vulkan pada Android. */
    val COMMON_SYSTEM_LIBS = setOf(
        "libc.so", "libm.so", "libdl.so", "liblog.so", "libz.so", "libandroid.so", "libnativewindow.so",
        "libsync.so", "libc++.so", "libcutils.so", "libutils.so", "libhardware.so", "libvulkan.so",
        "libEGL.so", "libGLESv2.so", "libdrm.so", "libexpat.so", "libbase.so", "libvndksupport.so",
        "libgralloctypes.so", "libui.so", "libhidlbase.so", "android.hardware.graphics.mapper@4.0.so",
        "libnativebase.so", "libbinder.so", "libbinder_ndk.so",
    )
    private val VERSION_RE = Regex("^[0-9]+\\.[0-9]+\\.[0-9]+(-.+)?$")

    fun validate(pkg: PackageContents, deviceApi: Int, systemLibExists: (String) -> Boolean = { false }): DriverValidation {
        val issues = ArrayList<ValidationIssue>()
        fun err(m: String) = issues.add(ValidationIssue(IssueLevel.ERROR, m))
        fun warn(m: String) = issues.add(ValidationIssue(IssueLevel.WARNING, m))
        fun info(m: String) = issues.add(ValidationIssue(IssueLevel.INFO, m))

        val metaPath = pkg.files.keys.filter { it.substringAfterLast('/') == "meta.json" && it.count { c -> c == '/' } <= 1 }
            .minByOrNull { it.length }
        if (metaPath == null) {
            err("meta.json tidak ditemukan. Paket harus berformat adrenotools (meta.json + library .so).")
            return DriverValidation(issues = issues)
        }
        val root = metaPath.substringBeforeLast('/', "").let { if (it.isEmpty()) "" else "$it/" }
        val obj: JsonObject = try {
            AppJson.parseToJsonElement(pkg.read(metaPath, 256 * 1024).decodeToString()).jsonObject
        } catch (e: Exception) {
            err("meta.json bukan JSON valid: ${e.message?.take(120)}")
            return DriverValidation(rootPrefix = root, issues = issues)
        }

        fun str(k: String, required: Boolean): String? {
            val p = obj[k] as? JsonPrimitive
            if (p == null || !p.isString || p.content.isBlank()) {
                if (required) err("Field wajib \"$k\" tidak ada atau bukan teks.")
                return null
            }
            return p.content.take(300)
        }
        fun num(k: String): Int? {
            val p = obj[k] as? JsonPrimitive
            val d = p?.takeIf { !it.isString }?.doubleOrNull
            if (d == null) { err("Field wajib \"$k\" tidak ada atau bukan angka."); return null }
            return d.toInt()
        }

        val schema = num("schemaVersion")
        val name = str("name", true)
        val author = str("author", true)
        val pkgVer = str("packageVersion", true)
        val vendor = str("vendor", true)
        val drvVer = str("driverVersion", true)
        val minApi = num("minApi")
        val lib = str("libraryName", false)
        val desc = str("description", false)

        if (schema != null && schema != 1) warn("schemaVersion $schema belum dikenal (diharapkan 1).")
        if (vendor != null) when (vendor) {
            "Mesa" -> info("Vendor Mesa (Turnip).")
            "Qualcomm" -> info("Vendor Qualcomm (driver proprietary yang dipaketkan ulang).")
            else -> warn("Vendor \"$vendor\" tidak dikenal (diharapkan Mesa atau Qualcomm).")
        }
        if (drvVer != null && !VERSION_RE.matches(drvVer)) warn("driverVersion \"$drvVer\" tidak mengikuti pola X.Y.Z.")
        if (minApi != null && minApi > deviceApi) err("Paket membutuhkan Android API $minApi, perangkat ini API $deviceApi.")
        if (lib == null) err("libraryName tidak ada: launcher tidak tahu library utama yang harus dimuat.")
        else if (lib.contains('/') || lib.contains('\\') || !lib.endsWith(".so")) err("libraryName tidak valid: \"$lib\".")

        // Laporan library.
        val pkgFiles = pkg.files.filterKeys { it.startsWith(root) }.mapKeys { it.key.removePrefix(root) }
        val nested = pkgFiles.keys.filter { it.contains('/') }
        if (nested.isNotEmpty()) info("${nested.size} file di subfolder diabaikan (adrenotools memuat dari satu folder).")
        val libs = pkgFiles.filterKeys { !it.contains('/') && it.endsWith(".so") }
        if (libs.isEmpty()) err("Tidak ada library .so di paket.")
        val reports = libs.map { (n, size) ->
            try {
                val bytes = pkg.read(root + n, 256 * 1024 * 1024)
                val elf = ElfInspector.inspect(ByteArraySource(bytes), bytes.size.toLong())
                if (!elf.is64Bit || !elf.isAarch64) err("$n bukan library ARM64 (${if (elf.is64Bit) "64-bit" else "32-bit"}, ${elf.machineName}).")
                if (!elf.isSharedObject) err("$n bukan shared object (ET_DYN).")
                LibraryReport(n, size, elf)
            } catch (e: Exception) {
                err("$n tidak dapat dibaca sebagai ELF: ${e.message?.take(100)}")
                LibraryReport(n, size, error = e.message)
            }
        }
        val others = pkgFiles.keys.filter { !it.contains('/') && !it.endsWith(".so") && it != "meta.json" }
        if (others.isNotEmpty()) info("File lain diabaikan: ${others.take(5).joinToString()}${if (others.size > 5) "…" else ""}")

        if (lib != null && !lib.contains('/')) {
            val main = reports.firstOrNull { it.name == lib }
            if (main == null) err("Library utama \"$lib\" tidak ada di paket.")
            else main.elf?.let { elf ->
                val ex = elf.exportsFound
                if (ex == null) info("Tabel simbol $lib tidak terbaca; ekspor tidak diperiksa.")
                else {
                    // adrenotools memuat driver lewat jalur HAL libvulkan (hw_get_module), yang hanya
                    // membutuhkan simbol HMI; titik masuk loader ICD desktop tidak dipakai di Android.
                    if (ElfInspector.HAL_SYMBOL !in ex)
                        warn("$lib tidak mengekspor simbol HAL \"${ElfInspector.HAL_SYMBOL}\" (HAL_MODULE_INFO_SYM); libvulkan Android tidak dapat memuatnya.")
                }
            }
        }

        // Dependensi.
        val provided = reports.flatMap { listOfNotNull(it.name, it.elf?.soname) }.toSet()
        val missing = LinkedHashSet<String>()
        reports.forEach { r -> r.elf?.needed?.forEach { dep ->
            if (dep !in provided && dep !in COMMON_SYSTEM_LIBS && !systemLibExists(dep)) missing += dep
        } }
        if (missing.isNotEmpty()) warn("Dependensi tidak ditemukan di paket/sistem: ${missing.joinToString()}. Driver mungkin gagal dimuat; jalankan uji untuk memastikan.")

        val meta = if (schema != null && name != null && author != null && pkgVer != null && vendor != null && drvVer != null && minApi != null && lib != null)
            DriverMeta(schema, name, desc, author, pkgVer, vendor, drvVer, minApi, lib) else null
        return DriverValidation(meta, root, reports, issues)
    }
}
