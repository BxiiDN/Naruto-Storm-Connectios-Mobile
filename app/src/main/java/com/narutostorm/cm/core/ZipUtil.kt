package com.narutostorm.cm.core

import java.io.File
import java.io.FileOutputStream
import java.io.InputStream
import java.io.OutputStream
import java.util.zip.CRC32
import java.util.zip.ZipEntry
import java.util.zip.ZipException
import java.util.zip.ZipFile
import java.util.zip.ZipOutputStream

enum class ArchiveType(val label: String) { ZIP("ZIP"), SEVEN_ZIP("7z"), RAR("RAR"), GZIP("gzip/tar.gz"), UNKNOWN("tidak dikenal") }

data class ZipItem(val path: String, val size: Long, val crc: Long, val isDirectory: Boolean)

data class ZipInspection(val items: List<ZipItem>, val unsafePaths: List<String>, val totalUncompressed: Long)

/** Utilitas ZIP dengan perlindungan zip-slip, verifikasi CRC, dan batas ukuran. */
object ZipUtil {
    fun detectType(header: ByteArray): ArchiveType {
        fun at(i: Int) = header.getOrNull(i)?.toInt()?.and(0xff) ?: -1
        return when {
            at(0) == 0x50 && at(1) == 0x4B && (at(2) == 0x03 || at(2) == 0x05) -> ArchiveType.ZIP
            at(0) == 0x37 && at(1) == 0x7A && at(2) == 0xBC && at(3) == 0xAF -> ArchiveType.SEVEN_ZIP
            at(0) == 0x52 && at(1) == 0x61 && at(2) == 0x72 && at(3) == 0x21 -> ArchiveType.RAR
            at(0) == 0x1F && at(1) == 0x8B -> ArchiveType.GZIP
            else -> ArchiveType.UNKNOWN
        }
    }

    /** Menormalkan path entri; null jika tidak aman (absolut, drive, '..', karakter kontrol). */
    fun safePath(name: String): String? {
        val n = name.replace('\\', '/')
        if (n.startsWith("/") || Regex("^[A-Za-z]:").containsMatchIn(n)) return null
        if (n.any { it.code < 0x20 }) return null
        val parts = n.split('/').filter { it.isNotEmpty() && it != "." }
        if (parts.any { it == ".." }) return null
        if (parts.isEmpty()) return null
        return parts.joinToString("/")
    }

    fun inspect(zip: File, maxEntries: Int = 50_000): ZipInspection {
        val items = ArrayList<ZipItem>()
        val unsafe = ArrayList<String>()
        var total = 0L
        ZipFile(zip).use { zf ->
            val en = zf.entries()
            var count = 0
            while (en.hasMoreElements()) {
                val e = en.nextElement()
                if (++count > maxEntries) throw ZipException("Arsip berisi lebih dari $maxEntries entri")
                val p = safePath(e.name)
                if (p == null) {
                    if (e.name.trim('/').isNotEmpty()) unsafe += e.name
                    continue
                }
                if (e.size < 0 && !e.isDirectory) throw ZipException("Ukuran entri tidak diketahui: ${e.name}")
                items += ZipItem(p, maxOf(e.size, 0), e.crc, e.isDirectory)
                if (!e.isDirectory) total += e.size
            }
        }
        return ZipInspection(items, unsafe, total)
    }

    fun readEntry(zip: File, path: String, maxBytes: Int = 4 * 1024 * 1024): ByteArray? = ZipFile(zip).use { zf ->
        val e = zf.entries().asSequence().firstOrNull { safePath(it.name) == path && !it.isDirectory } ?: return null
        if (e.size > maxBytes) throw ZipException("Entri $path terlalu besar untuk dibaca")
        zf.getInputStream(e).use { it.readBytes() }
    }

    /**
     * Ekstrak entri terpilih. [map] mengembalikan path tujuan relatif atau null untuk dilewati.
     * CRC diverifikasi; path tujuan dipastikan tetap di dalam [dest].
     */
    fun extract(zip: File, dest: File, map: (String) -> String?, onProgress: (Long) -> Unit = {}) {
        val destCanon = dest.canonicalFile
        destCanon.mkdirs()
        var done = 0L
        ZipFile(zip).use { zf ->
            for (e in zf.entries().asSequence()) {
                if (e.isDirectory) continue
                val p = safePath(e.name) ?: continue
                val rel = map(p) ?: continue
                val out = File(destCanon, rel).canonicalFile
                if (!out.path.startsWith(destCanon.path + File.separator)) throw ZipException("Path keluar folder tujuan: ${e.name}")
                out.parentFile?.mkdirs()
                val crc = CRC32()
                zf.getInputStream(e).use { input ->
                    FileOutputStream(out).use { os ->
                        val buf = ByteArray(64 * 1024)
                        while (true) {
                            val r = input.read(buf)
                            if (r < 0) break
                            crc.update(buf, 0, r)
                            os.write(buf, 0, r)
                            done += r
                        }
                        os.fd.sync()
                    }
                }
                if (e.crc != -1L && crc.value != e.crc) throw ZipException("CRC tidak cocok (arsip rusak): ${e.name}")
                onProgress(done)
            }
        }
    }

    /** Kemas isi [src] (rekursif) ke [out]. Mengembalikan jumlah file. */
    fun zipDirectory(src: File, out: OutputStream, prefix: String = ""): Int {
        var n = 0
        ZipOutputStream(out).use { zos ->
            src.walkTopDown().filter { it.isFile }.forEach { f ->
                val rel = prefix + f.relativeTo(src).invariantSeparatorsPath
                zos.putNextEntry(ZipEntry(rel).apply { time = f.lastModified() })
                f.inputStream().use { it.copyTo(zos) }
                zos.closeEntry()
                n++
            }
        }
        return n
    }

    fun copyStream(input: InputStream, target: File, limitBytes: Long = Long.MAX_VALUE): Long {
        target.parentFile?.mkdirs()
        var total = 0L
        FileOutputStream(target).use { os ->
            val buf = ByteArray(64 * 1024)
            while (true) {
                val r = input.read(buf)
                if (r < 0) break
                total += r
                if (total > limitBytes) throw StorageException("File melebihi batas ${Format.bytes(limitBytes)}")
                os.write(buf, 0, r)
            }
            os.fd.sync()
        }
        return total
    }
}
