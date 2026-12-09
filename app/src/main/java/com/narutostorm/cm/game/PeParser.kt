package com.narutostorm.cm.game

import kotlinx.serialization.Serializable
import kotlin.math.min

/** Sumber baca acak (file lokal, file descriptor SAF, atau array untuk pengujian). */
fun interface RandomAccessSource {
    /** Membaca hingga [size] byte dari [offset]; mengembalikan lebih sedikit bila mencapai akhir file. */
    fun read(offset: Long, size: Int): ByteArray
}

class ByteArraySource(private val data: ByteArray) : RandomAccessSource {
    override fun read(offset: Long, size: Int): ByteArray {
        if (offset < 0 || offset >= data.size) return ByteArray(0)
        val end = min(data.size.toLong(), offset + size).toInt()
        return data.copyOfRange(offset.toInt(), end)
    }
}

class PeFormatException(msg: String) : Exception(msg)

@Serializable
data class PeInfo(
    val machine: String,
    val is64Bit: Boolean,
    val subsystem: String,
    val isDll: Boolean,
    val linkTimestamp: Long,
    val fileVersion: String? = null,
    val productVersion: String? = null,
    val strings: Map<String, String> = emptyMap(),
) {
    val productName: String? get() = strings["ProductName"]?.takeIf { it.isNotBlank() }
    val bestVersion: String? get() = strings["ProductVersion"]?.takeIf { it.isNotBlank() } ?: productVersion ?: fileVersion
}

/**
 * Parser header PE (Windows EXE/DLL) dan resource VS_VERSIONINFO.
 * Hanya membaca; tidak pernah mengeksekusi apa pun. Dipakai untuk menampilkan versi terdeteksi.
 */
object PeParser {
    private const val MAX_VERSION_RES = 64 * 1024

    fun parse(src: RandomAccessSource, fileSize: Long): PeInfo {
        val dos = src.read(0, 64)
        if (dos.size < 64 || dos[0] != 'M'.code.toByte() || dos[1] != 'Z'.code.toByte()) throw PeFormatException("Bukan file PE (tanpa header MZ)")
        val peOff = u32(dos, 0x3C)
        if (peOff <= 0 || peOff > fileSize - 24 || peOff > 16 * 1024 * 1024) throw PeFormatException("Offset header PE tidak valid")
        val nt = src.read(peOff, 24)
        if (nt.size < 24 || nt[0] != 'P'.code.toByte() || nt[1] != 'E'.code.toByte() || nt[2].toInt() != 0 || nt[3].toInt() != 0)
            throw PeFormatException("Tanda tangan PE tidak ditemukan")
        val machine = u16(nt, 4)
        val numSections = u16(nt, 6)
        val timestamp = u32(nt, 8)
        val optSize = u16(nt, 20)
        val characteristics = u16(nt, 22)
        val opt = src.read(peOff + 24, optSize)
        if (opt.size < optSize || optSize < 96) throw PeFormatException("Optional header terpotong")
        val magic = u16(opt, 0)
        val is64 = when (magic) {
            0x20b -> true
            0x10b -> false
            else -> throw PeFormatException("Magic optional header tidak dikenal: 0x" + magic.toString(16))
        }
        val subsystem = u16(opt, 68)
        val numDirsOff = if (is64) 108 else 92
        val dirsOff = if (is64) 112 else 96
        val numDirs = if (opt.size >= numDirsOff + 4) u32(opt, numDirsOff).toInt() else 0
        var resRva = 0L
        if (numDirs > 2 && opt.size >= dirsOff + 3 * 8) resRva = u32(opt, dirsOff + 2 * 8)

        val secTable = src.read(peOff + 24 + optSize, numSections.coerceAtMost(96) * 40)
        val sections = (0 until secTable.size / 40).map { i ->
            val o = i * 40
            Section(u32(secTable, o + 12), maxOf(u32(secTable, o + 8), u32(secTable, o + 16)), u32(secTable, o + 20), u32(secTable, o + 16))
        }

        var fileVer: String? = null
        var prodVer: String? = null
        var strings: Map<String, String> = emptyMap()
        if (resRva != 0L) {
            runCatching { findVersionResource(src, sections, resRva) }.getOrNull()?.let { data ->
                val v = parseVersionInfo(data)
                fileVer = v.first
                prodVer = v.second
                strings = v.third
            }
        }
        return PeInfo(
            machine = machineName(machine),
            is64Bit = is64,
            subsystem = subsystemName(subsystem),
            isDll = characteristics and 0x2000 != 0,
            linkTimestamp = timestamp,
            fileVersion = fileVer,
            productVersion = prodVer,
            strings = strings,
        )
    }

    private data class Section(val va: Long, val vsize: Long, val rawPtr: Long, val rawSize: Long)

    private fun rvaToOffset(sections: List<Section>, rva: Long): Long? {
        for (s in sections) if (rva >= s.va && rva < s.va + s.vsize) {
            val delta = rva - s.va
            if (delta >= s.rawSize) return null
            return s.rawPtr + delta
        }
        return null
    }

    private fun findVersionResource(src: RandomAccessSource, sections: List<Section>, resRva: Long): ByteArray? {
        val base = rvaToOffset(sections, resRva) ?: return null
        fun dirEntries(relOff: Long): List<Pair<Long, Long>> {
            val hdr = src.read(base + relOff, 16)
            if (hdr.size < 16) return emptyList()
            val n = (u16(hdr, 12) + u16(hdr, 14)).coerceAtMost(4096)
            val ents = src.read(base + relOff + 16, n * 8)
            return (0 until ents.size / 8).map { u32(ents, it * 8) to u32(ents, it * 8 + 4) }
        }
        val type = dirEntries(0).firstOrNull { (id, _) -> id == 16L } ?: return null // RT_VERSION
        if (type.second and 0x80000000L == 0L) return null
        val name = dirEntries(type.second and 0x7fffffffL).firstOrNull() ?: return null
        var dataEntryOff = name.second
        if (dataEntryOff and 0x80000000L != 0L) {
            val langs = dirEntries(dataEntryOff and 0x7fffffffL)
            val lang = langs.firstOrNull { it.first == 0x409L } ?: langs.firstOrNull() ?: return null
            dataEntryOff = lang.second
            if (dataEntryOff and 0x80000000L != 0L) return null
        }
        val de = src.read(base + dataEntryOff, 16)
        if (de.size < 8) return null
        val dataRva = u32(de, 0)
        val size = u32(de, 4).toInt().coerceIn(0, MAX_VERSION_RES)
        val off = rvaToOffset(sections, dataRva) ?: return null
        return src.read(off, size)
    }

    private class Block(val key: String, val valueStart: Int, val valueBytes: Int, val type: Int, val childStart: Int, val end: Int)

    private fun align4(x: Int) = (x + 3) and 3.inv()

    private fun readBlock(b: ByteArray, off: Int, limit: Int): Block? {
        if (off + 6 > limit) return null
        val len = u16(b, off)
        if (len < 6) return null
        val end = min(off + len, limit)
        val valLen = u16(b, off + 2)
        val type = u16(b, off + 4)
        var p = off + 6
        val sb = StringBuilder()
        while (p + 1 < end) {
            val c = u16(b, p)
            p += 2
            if (c == 0) break
            sb.append(c.toChar())
        }
        p = align4(p)
        val valueBytes = if (type == 1) valLen * 2 else valLen
        val childStart = align4(min(p + valueBytes, end))
        return Block(sb.toString(), p, valueBytes, type, childStart, end)
    }

    private fun children(b: ByteArray, parent: Block): List<Block> {
        val out = ArrayList<Block>()
        var c = parent.childStart
        while (c < parent.end) {
            val ch = readBlock(b, c, parent.end) ?: break
            out += ch
            val next = align4(ch.end)
            if (next <= c) break
            c = next
        }
        return out
    }

    private fun utf16z(b: ByteArray, start: Int, end: Int): String {
        val sb = StringBuilder()
        var p = start
        while (p + 1 < end) {
            val c = u16(b, p)
            if (c == 0) break
            sb.append(c.toChar())
            p += 2
        }
        return sb.toString().trim()
    }

    /** Mengembalikan (FileVersion tetap, ProductVersion tetap, tabel string). */
    internal fun parseVersionInfo(b: ByteArray): Triple<String?, String?, Map<String, String>> {
        val root = readBlock(b, 0, b.size) ?: return Triple(null, null, emptyMap())
        if (root.key != "VS_VERSION_INFO") return Triple(null, null, emptyMap())
        var fileVer: String? = null
        var prodVer: String? = null
        if (root.valueBytes >= 52 && root.valueStart + 52 <= b.size && u32(b, root.valueStart) == 0xFEEF04BDL) {
            val s = root.valueStart
            fileVer = ver(u32(b, s + 8), u32(b, s + 12))
            prodVer = ver(u32(b, s + 16), u32(b, s + 20))
        }
        val strings = LinkedHashMap<String, String>()
        for (ch in children(b, root)) {
            if (ch.key != "StringFileInfo") continue
            val tables = children(b, ch)
            val table = tables.firstOrNull { it.key.startsWith("0409", true) } ?: tables.firstOrNull() ?: continue
            for (s in children(b, table)) {
                if (s.key.isNotEmpty() && s.key.length <= 64) strings[s.key] = utf16z(b, s.valueStart, s.end).take(256)
            }
        }
        return Triple(fileVer, prodVer, strings)
    }

    private fun ver(ms: Long, ls: Long) = "${ms ushr 16}.${ms and 0xffff}.${ls ushr 16}.${ls and 0xffff}"

    private fun machineName(m: Int) = when (m) {
        0x8664 -> "x86-64"
        0x14c -> "x86 (32-bit)"
        0xAA64 -> "ARM64"
        0x1c4 -> "ARMv7"
        else -> "0x" + m.toString(16)
    }

    private fun subsystemName(s: Int) = when (s) {
        2 -> "Windows GUI"
        3 -> "Windows Console"
        1 -> "Native"
        else -> "Subsystem $s"
    }

    internal fun u16(b: ByteArray, o: Int): Int = (b[o].toInt() and 0xff) or ((b[o + 1].toInt() and 0xff) shl 8)
    internal fun u32(b: ByteArray, o: Int): Long = (u16(b, o).toLong()) or (u16(b, o + 2).toLong() shl 16)
}
