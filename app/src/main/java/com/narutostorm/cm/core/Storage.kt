package com.narutostorm.cm.core

import kotlinx.serialization.KSerializer
import kotlinx.serialization.json.Json
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.text.DecimalFormat

val AppJson = Json {
    ignoreUnknownKeys = true
    encodeDefaults = true
    prettyPrint = true
    explicitNulls = false
}

/** Kesalahan penyimpanan dengan pesan yang ramah pengguna. */
class StorageException(message: String, cause: Throwable? = null) : IOException(message, cause)

object StorageErrors {
    fun friendly(e: Throwable): String {
        val msg = (e.message ?: "") + " " + (e.cause?.message ?: "")
        return when {
            e is StorageException -> e.message ?: "Kesalahan penyimpanan"
            msg.contains("ENOSPC") || msg.contains("No space left", ignoreCase = true) ->
                "Ruang penyimpanan habis. Kosongkan ruang lalu coba lagi."
            e is SecurityException || msg.contains("EACCES") || msg.contains("Permission denied", true) ->
                "Akses ditolak. Izin folder mungkin dicabut; pilih ulang folder."
            msg.contains("ENOENT") || e is java.io.FileNotFoundException ->
                "File atau folder tidak ditemukan (mungkin dipindahkan atau dihapus)."
            e is java.util.zip.ZipException -> "Arsip rusak atau bukan format ZIP yang valid."
            else -> e.message ?: e.javaClass.simpleName
        }
    }

    fun ensureSpace(dir: File, neededBytes: Long, marginBytes: Long = 32L * 1024 * 1024) {
        dir.mkdirs()
        val free = dir.usableSpace
        if (free < neededBytes + marginBytes) {
            throw StorageException(
                "Ruang penyimpanan tidak cukup: butuh ${Format.bytes(neededBytes + marginBytes)}, tersedia ${Format.bytes(free)}."
            )
        }
    }
}

/** Penulisan atomik: tulis ke file sementara, sync, lalu rename. */
object AtomicFiles {
    fun write(target: File, bytes: ByteArray) {
        target.parentFile?.mkdirs()
        val tmp = File(target.parentFile, ".${target.name}.tmp")
        try {
            FileOutputStream(tmp).use { out ->
                out.write(bytes)
                out.flush()
                out.fd.sync()
            }
            if (!tmp.renameTo(target)) {
                target.delete()
                if (!tmp.renameTo(target)) throw StorageException("Gagal mengganti ${target.name}")
            }
        } catch (e: IOException) {
            tmp.delete()
            throw if (e is StorageException) e else StorageException(StorageErrors.friendly(e), e)
        }
    }

    fun writeText(target: File, text: String) = write(target, text.toByteArray(Charsets.UTF_8))
}

/** Penyimpanan JSON persisten. File rusak dipindahkan ke *.corrupt lalu nilai bawaan dipakai. */
class JsonStore<T>(
    private val file: File,
    private val serializer: KSerializer<T>,
    private val default: () -> T,
) {
    var lastLoadError: String? = null
        private set

    @Synchronized
    fun load(): T {
        if (!file.exists()) return default()
        return try {
            AppJson.decodeFromString(serializer, file.readText())
        } catch (e: Exception) {
            lastLoadError = "Konfigurasi ${file.name} rusak dan diganti bawaan: ${e.message}"
            AppLog.w("JsonStore", lastLoadError!!)
            file.renameTo(File(file.parentFile, file.name + ".corrupt-" + System.currentTimeMillis()))
            default()
        }
    }

    @Synchronized
    fun save(value: T) {
        AtomicFiles.writeText(file, AppJson.encodeToString(serializer, value))
    }
}

object Format {
    private val dec = DecimalFormat("#,##0.0")
    fun bytes(b: Long): String {
        if (b < 1024) return "$b B"
        val kb = b / 1024.0
        if (kb < 1024) return dec.format(kb) + " KB"
        val mb = kb / 1024.0
        if (mb < 1024) return dec.format(mb) + " MB"
        return dec.format(mb / 1024.0) + " GB"
    }

    fun dateTime(ms: Long): String =
        if (ms <= 0) "-" else java.text.SimpleDateFormat("dd MMM yyyy HH:mm", java.util.Locale("id", "ID")).format(java.util.Date(ms))

    fun stamp(ms: Long = System.currentTimeMillis()): String =
        java.text.SimpleDateFormat("yyyyMMdd-HHmmss", java.util.Locale.US).format(java.util.Date(ms))

    fun duration(ms: Long): String = if (ms < 1000) "$ms ms" else String.format(java.util.Locale.US, "%.1f dtk", ms / 1000.0)
}

/** Nama aman untuk folder/file internal. */
fun safeName(s: String, max: Int = 40): String =
    s.lowercase().replace(Regex("[^a-z0-9._-]+"), "-").trim('-', '.').take(max).ifEmpty { "item" }

/** Nama file aman yang mempertahankan huruf besar/kecil (penting untuk nama file save). */
fun safeFileName(s: String, max: Int = 120): String {
    val cleaned = s.replace(Regex("[/\\\\:*?\"<>|\\u0000-\\u001f]"), "_").trim().take(max)
    return if (cleaned.isEmpty() || cleaned == "." || cleaned == "..") "file" else cleaned
}

/** Membaca maksimal [limit] byte (kompatibel API 29; InputStream.readNBytes butuh API 33). */
fun readLimited(input: java.io.InputStream, limit: Int): ByteArray {
    val out = java.io.ByteArrayOutputStream()
    val buf = ByteArray(16 * 1024)
    while (out.size() < limit) {
        val r = input.read(buf, 0, minOf(buf.size, limit - out.size()))
        if (r < 0) break
        out.write(buf, 0, r)
    }
    return out.toByteArray()
}
