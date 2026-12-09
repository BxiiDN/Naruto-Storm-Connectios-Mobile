package com.narutostorm.cm.driver

import com.narutostorm.cm.game.RandomAccessSource
import kotlinx.serialization.Serializable

@Serializable
data class ElfInfo(
    val is64Bit: Boolean,
    val littleEndian: Boolean,
    val machine: Int,
    val type: Int,
    val soname: String? = null,
    val needed: List<String> = emptyList(),
    /** Simbol terpilih yang ditemukan terdefinisi di .dynsym; null jika tabel simbol tidak terbaca. */
    val exportsFound: List<String>? = null,
    val maxLoadAlign: Long = 0,
) {
    val isAarch64 get() = machine == EM_AARCH64
    val isSharedObject get() = type == ET_DYN
    val machineName: String get() = when (machine) {
        EM_AARCH64 -> "AArch64 (ARM64)"
        40 -> "ARM (32-bit)"
        62 -> "x86-64"
        3 -> "x86"
        else -> "mesin $machine"
    }

    companion object {
        const val EM_AARCH64 = 183
        const val ET_DYN = 3
    }
}

class ElfFormatException(msg: String) : Exception(msg)

/** Pembaca header ELF64 little-endian: DT_NEEDED, DT_SONAME, dan simbol ekspor terpilih. Hanya membaca. */
object ElfInspector {
    /**
     * Nama simbol HAL Vulkan Android. Di <hardware/hardware.h> HAL_MODULE_INFO_SYM adalah makro
     * untuk "HMI"; libvulkan (dan adrenotools) mencari simbol "HMI", bukan nama makronya.
     */
    const val HAL_SYMBOL = "HMI"

    val INTERESTING_SYMBOLS = setOf(
        "vk_icdGetInstanceProcAddr", "vk_icdNegotiateLoaderICDInterfaceVersion",
        "vkGetInstanceProcAddr", HAL_SYMBOL,
    )

    fun inspect(src: RandomAccessSource, fileSize: Long, wanted: Set<String> = INTERESTING_SYMBOLS): ElfInfo {
        val h = src.read(0, 64)
        if (h.size < 20 || h[0].toInt() != 0x7f || h[1] != 'E'.code.toByte() || h[2] != 'L'.code.toByte() || h[3] != 'F'.code.toByte())
            throw ElfFormatException("Bukan file ELF")
        val is64 = h[4].toInt() == 2
        val le = h[5].toInt() == 1
        val type = u16(h, 16)
        val machine = u16(h, 18)
        if (!is64 || !le || h.size < 64) return ElfInfo(is64, le, machine, type)

        val phoff = u64(h, 32)
        val shoff = u64(h, 40)
        val phentsize = u16(h, 54)
        val phnum = u16(h, 56)
        val shentsize = u16(h, 58)
        val shnum = u16(h, 60)

        data class Ph(val type: Long, val offset: Long, val vaddr: Long, val filesz: Long, val align: Long)
        val phs = ArrayList<Ph>()
        if (phentsize >= 56 && phnum in 1..256 && phoff in 1 until fileSize) {
            val tbl = src.read(phoff, phentsize * phnum)
            for (i in 0 until tbl.size / phentsize) {
                val o = i * phentsize
                phs += Ph(u32(tbl, o), u64(tbl, o + 8), u64(tbl, o + 16), u64(tbl, o + 32), u64(tbl, o + 48))
            }
        }
        val loads = phs.filter { it.type == 1L }
        fun vaddrToOff(v: Long): Long? = loads.firstOrNull { v >= it.vaddr && v < it.vaddr + it.filesz }?.let { it.offset + (v - it.vaddr) }

        val needed = ArrayList<String>()
        var soname: String? = null
        phs.firstOrNull { it.type == 2L }?.let { dyn ->
            val data = src.read(dyn.offset, dyn.filesz.coerceAtMost(64 * 1024).toInt())
            var strtab = 0L
            var strsz = 0L
            val neededOffs = ArrayList<Long>()
            var sonameOff = -1L
            var i = 0
            while (i + 16 <= data.size) {
                val tag = u64(data, i)
                val v = u64(data, i + 8)
                when (tag) {
                    0L -> break
                    1L -> neededOffs += v
                    5L -> strtab = v
                    10L -> strsz = v
                    14L -> sonameOff = v
                }
                i += 16
            }
            val strOff = vaddrToOff(strtab)
            if (strOff != null && strsz in 1..(4 * 1024 * 1024)) {
                val strs = src.read(strOff, strsz.toInt())
                fun cstr(o: Long): String? = if (o < 0 || o >= strs.size) null else {
                    var e = o.toInt()
                    while (e < strs.size && strs[e].toInt() != 0) e++
                    String(strs, o.toInt(), e - o.toInt(), Charsets.UTF_8)
                }
                neededOffs.mapNotNullTo(needed) { cstr(it) }
                if (sonameOff >= 0) soname = cstr(sonameOff)
            }
        }

        var exports: List<String>? = null
        if (shentsize >= 64 && shnum in 1..4096 && shoff in 1 until fileSize) {
            val tbl = src.read(shoff, shentsize * shnum)
            data class Sh(val type: Long, val offset: Long, val size: Long, val link: Long, val entsize: Long)
            val shs = (0 until tbl.size / shentsize).map { k ->
                val o = k * shentsize
                Sh(u32(tbl, o + 4), u64(tbl, o + 24), u64(tbl, o + 32), u32(tbl, o + 40), u64(tbl, o + 56))
            }
            val dynsym = shs.firstOrNull { it.type == 11L }
            if (dynsym != null && dynsym.link < shs.size && dynsym.entsize >= 24 && dynsym.size <= 32L * 1024 * 1024) {
                val strSec = shs[dynsym.link.toInt()]
                val syms = src.read(dynsym.offset, dynsym.size.toInt())
                val strs = src.read(strSec.offset, strSec.size.coerceAtMost(32L * 1024 * 1024).toInt())
                val found = LinkedHashSet<String>()
                var o = 0
                val es = dynsym.entsize.toInt()
                while (o + 24 <= syms.size) {
                    val nameOff = u32(syms, o).toInt()
                    val shndx = u16(syms, o + 6)
                    if (shndx != 0 && nameOff in 1 until strs.size) {
                        var e = nameOff
                        while (e < strs.size && strs[e].toInt() != 0) e++
                        val n = String(strs, nameOff, e - nameOff, Charsets.UTF_8)
                        if (n in wanted) found += n
                    }
                    o += es
                }
                exports = found.toList()
            }
        }
        return ElfInfo(is64, le, machine, type, soname, needed, exports, loads.maxOfOrNull { it.align } ?: 0)
    }

    private fun u16(b: ByteArray, o: Int) = (b[o].toInt() and 0xff) or ((b[o + 1].toInt() and 0xff) shl 8)
    private fun u32(b: ByteArray, o: Int): Long = u16(b, o).toLong() or (u16(b, o + 2).toLong() shl 16)
    private fun u64(b: ByteArray, o: Int): Long = u32(b, o) or (u32(b, o + 4) shl 32)
}
