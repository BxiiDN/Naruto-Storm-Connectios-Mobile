package com.narutostorm.cm.game

import kotlinx.serialization.Serializable
import kotlin.math.ln

/**
 * Analisis kesiapan EXE untuk runtime native (static recompilation). Hanya membaca header PE,
 * tabel import, .pdata, TLS, dan sampel byte section. Tidak menjalankan atau mengubah apa pun.
 * Hasilnya adalah PETUNJUK untuk tahap pengembangan berikutnya, bukan jaminan kompatibilitas.
 */
@Serializable
data class ExeSection(val name: String, val rva: Long, val virtualSize: Long, val rawSize: Long, val executable: Boolean, val entropy: Double?)

@Serializable
data class SubsystemNeed(val area: String, val dlls: List<String>, val importCount: Int, val implemented: Int)

@Serializable
data class ExeReadiness(
    val path: String,
    val is64Bit: Boolean,
    val sections: List<ExeSection>,
    val importsByDll: Map<String, List<String>>,
    val importCount: Int,
    val implementedImports: Int,
    val pdataFunctions: Int,
    val hasRelocations: Boolean,
    val tlsCallbacks: Int,
    val subsystems: List<SubsystemNeed>,
    val protectionHints: List<String>,
)

object ExeReadinessAnalyzer {
    /**
     * Fungsi Win32 yang sudah diimplementasikan runtime (recomp/runtime/src/win32_kernel32.c).
     * Uji unit RuntimeShimSyncTest memastikan daftar ini sama dengan sumber C.
     */
    val IMPLEMENTED_KERNEL32 = setOf(
        "GetLastError", "SetLastError", "GetStdHandle", "WriteFile", "WriteConsoleA", "ReadFile",
        "CreateFileW", "CreateFileA", "CloseHandle", "SetFilePointerEx", "SetFilePointer", "GetFileSizeEx", "GetFileSize",
        "GetFileAttributesW", "GetFileAttributesA", "CreateDirectoryW", "CreateDirectoryA", "DeleteFileW", "DeleteFileA",
        "GetProcessHeap", "HeapAlloc", "HeapFree", "HeapSize", "HeapReAlloc", "VirtualAlloc", "VirtualFree",
        "ExitProcess", "GetCurrentProcess", "GetCurrentThread", "GetCurrentProcessId", "GetCurrentThreadId", "IsDebuggerPresent",
        "GetTickCount", "GetTickCount64", "QueryPerformanceFrequency", "QueryPerformanceCounter", "Sleep", "GetSystemTimeAsFileTime",
        "GetCommandLineA", "GetCommandLineW", "GetModuleHandleW", "GetModuleHandleA", "LoadLibraryA", "LoadLibraryW", "FreeLibrary",
        "GetProcAddress", "GetModuleFileNameW", "GetModuleFileNameA", "GetCurrentDirectoryW",
        "OutputDebugStringA", "OutputDebugStringW", "GetEnvironmentVariableW", "GetEnvironmentVariableA", "GetStartupInfoW",
        "InitializeCriticalSection", "InitializeCriticalSectionAndSpinCount", "InitializeCriticalSectionEx",
        "EnterCriticalSection", "LeaveCriticalSection", "TryEnterCriticalSection", "DeleteCriticalSection",
        "TlsAlloc", "TlsFree", "TlsGetValue", "TlsSetValue", "MultiByteToWideChar", "WideCharToMultiByte",
    )

    private val AREAS: List<Pair<String, List<String>>> = listOf(
        "Sistem (file, memori, thread, waktu)" to listOf("kernel32", "kernelbase", "ntdll", "api-ms-win-core", "api-ms-win-crt", "ucrtbase", "vcruntime", "msvcp"),
        "Renderer Direct3D/DXGI" to listOf("d3d11", "d3d12", "dxgi", "d3dcompiler", "d3d9", "d3dx"),
        "Input controller" to listOf("xinput", "dinput", "hid"),
        "Audio" to listOf("xaudio", "dsound", "winmm", "mmdevapi", "mfplat", "mfreadwrite"),
        "Jendela & sistem input Windows" to listOf("user32", "gdi32", "imm32", "dwmapi", "uxtheme", "comctl32"),
        "Steamworks" to listOf("steam_api"),
        "Jaringan" to listOf("ws2_32", "winhttp", "wininet", "iphlpapi", "dnsapi"),
        "Layanan Windows lain (COM, shell, registry, kripto)" to listOf("advapi32", "shell32", "ole32", "oleaut32", "shlwapi", "crypt32", "bcrypt", "version", "setupapi", "wintrust", "secur32", "userenv", "psapi", "dbghelp"),
    )

    fun areaOf(dll: String): String {
        val d = dll.lowercase()
        return AREAS.firstOrNull { (_, prefixes) -> prefixes.any { d.startsWith(it) } }?.first ?: "Lainnya"
    }

    private fun u16(b: ByteArray, o: Int) = PeParser.u16(b, o)
    private fun u32(b: ByteArray, o: Int) = PeParser.u32(b, o)

    private class Sec(val name: String, val va: Long, val vsize: Long, val raw: Long, val rawSize: Long, val chars: Long)

    fun analyze(path: String, src: RandomAccessSource, fileSize: Long, sampleChunks: Int = 16, chunkSize: Int = 64 * 1024): ExeReadiness {
        val dos = src.read(0, 64)
        if (dos.size < 64 || dos[0] != 'M'.code.toByte() || dos[1] != 'Z'.code.toByte()) throw PeFormatException("Bukan file PE")
        val pe = u32(dos, 0x3C)
        if (pe <= 0 || pe > fileSize - 24) throw PeFormatException("Header PE tidak valid")
        val nt = src.read(pe, 24)
        if (nt.size < 24 || u32(nt, 0) != 0x4550L) throw PeFormatException("Tanda tangan PE tidak ditemukan")
        val nsec = u16(nt, 6).coerceAtMost(96)
        val optSize = u16(nt, 20)
        val opt = src.read(pe + 24, optSize)
        val is64 = opt.size >= 2 && u16(opt, 0) == 0x20b
        val dirBase = if (is64) 112 else 96
        val ndirs = if (opt.size >= dirBase) u32(opt, dirBase - 4).toInt() else 0
        fun dir(i: Int): Pair<Long, Long> =
            if (i < ndirs && opt.size >= dirBase + i * 8 + 8) u32(opt, dirBase + i * 8) to u32(opt, dirBase + i * 8 + 4) else 0L to 0L
        val st = src.read(pe + 24 + optSize, nsec * 40)
        val secs = (0 until st.size / 40).map { i ->
            val o = i * 40
            val nm = String(st, o, 8, Charsets.ISO_8859_1).trimEnd('\u0000')
            Sec(nm, u32(st, o + 12), u32(st, o + 8), u32(st, o + 20), u32(st, o + 16), u32(st, o + 36))
        }
        fun rvaOff(rva: Long): Long? = secs.firstOrNull { rva >= it.va && rva < it.va + maxOf(it.vsize, it.rawSize) }
            ?.let { if (rva - it.va < it.rawSize) it.raw + (rva - it.va) else null }
        fun readRva(rva: Long, n: Int): ByteArray? = rvaOff(rva)?.let { src.read(it, n) }
        fun cstr(rva: Long, max: Int = 256): String? = readRva(rva, max)?.let { b ->
            val end = b.indexOf(0).let { if (it < 0) b.size else it }
            String(b, 0, end, Charsets.ISO_8859_1)
        }

        // Import (PE32+: entri 64-bit).
        val imports = LinkedHashMap<String, MutableList<String>>()
        val (impRva, _) = dir(1)
        if (impRva != 0L && is64) {
            var d = impRva
            for (guard in 0 until 4096) {
                val desc = readRva(d, 20) ?: break
                if (desc.size < 20) break
                val ilt = u32(desc, 0); val nameRva = u32(desc, 12); val iat = u32(desc, 16)
                if (nameRva == 0L && iat == 0L) break
                val dll = (cstr(nameRva) ?: "?").lowercase()
                val names = imports.getOrPut(dll) { ArrayList() }
                val look = if (ilt != 0L) ilt else iat
                for (k in 0 until 20000) {
                    val e = readRva(look + k * 8L, 8) ?: break
                    if (e.size < 8) break
                    val lo = u32(e, 0); val hi = u32(e, 4)
                    if (lo == 0L && hi == 0L) break
                    names += if (hi and 0x80000000L != 0L) "#${lo and 0xffff}" else (cstr(lo + 2, 128) ?: "?")
                }
                d += 20
            }
        }
        val importCount = imports.values.sumOf { it.size }
        val implemented = imports.entries.sumOf { (dll, names) ->
            if (areaOf(dll).startsWith("Sistem") && (dll.startsWith("kernel32") || dll.startsWith("kernelbase") || dll.startsWith("api-ms-win-core")))
                names.count { it in IMPLEMENTED_KERNEL32 } else 0
        }

        val (pdataRva, pdataSize) = dir(3)
        val (_, relocSize) = dir(5)
        val (tlsRva, _) = dir(9)
        var tlsCount = 0
        if (tlsRva != 0L && is64) {
            val tls = readRva(tlsRva, 40)
            val imageBase = if (opt.size >= 32) (u32(opt, 24) or (u32(opt, 28) shl 32)) else 0L
            if (tls != null && tls.size >= 32) {
                val cb = u32(tls, 24) or (u32(tls, 28) shl 32)
                if (cb != 0L) {
                    val arr = readRva(cb - imageBase, 8 * 32)
                    if (arr != null) for (i in 0 until arr.size / 8) { if (u32(arr, i * 8) == 0L && u32(arr, i * 8 + 4) == 0L) break; tlsCount++ }
                }
            }
        }

        val sections = secs.map { s ->
            val exec = s.chars and 0x20000000L != 0L
            ExeSection(s.name, s.va, s.vsize, s.rawSize, exec, entropy(src, s.raw, s.rawSize, fileSize, sampleChunks, chunkSize))
        }

        val hints = ArrayList<String>()
        val names = secs.map { it.name.lowercase() }
        if (".bind" in names) hints += "Section .bind: indikasi SteamStub (pembungkus DRM Steam)."
        if (names.any { it.startsWith(".vmp") }) hints += "Section .vmp*: indikasi VMProtect."
        if (names.any { it.startsWith(".themida") || it.startsWith(".winlice") }) hints += "Section Themida/WinLicense terdeteksi."
        if (names.any { it.startsWith(".enigma") }) hints += "Section Enigma Protector terdeteksi."
        sections.filter { it.executable && (it.entropy ?: 0.0) > 7.2 }.forEach {
            hints += "Section kode ${it.name} berentropi tinggi (${"%.2f".format(it.entropy)}): kemungkinan terenkripsi/terkompresi. Kode terenkripsi tidak dapat direkompilasi statis."
        }
        val execBytes = sections.filter { it.executable }.sumOf { it.virtualSize }
        val pdataFns = (pdataSize / 12).toInt()
        if (execBytes > 4L * 1024 * 1024 && pdataFns < execBytes / 4096) hints += "Entri .pdata sedikit untuk ukuran kodenya: sebagian kode mungkin dibuat saat runtime/terlindungi."
        if (!is64) hints += "EXE bukan 64-bit; runtime saat ini hanya mendukung x86-64."

        val needs = imports.entries.groupBy({ areaOf(it.key) }, { it }).map { (area, list) ->
            SubsystemNeed(
                area = area,
                dlls = list.map { it.key }.sorted(),
                importCount = list.sumOf { it.value.size },
                implemented = if (area.startsWith("Sistem")) list.sumOf { (dll, n) -> if (dll.startsWith("kernel32") || dll.startsWith("kernelbase") || dll.startsWith("api-ms-win-core")) n.count { it in IMPLEMENTED_KERNEL32 } else 0 } else 0,
            )
        }.sortedByDescending { it.importCount }

        return ExeReadiness(
            path = path, is64Bit = is64, sections = sections, importsByDll = imports, importCount = importCount,
            implementedImports = implemented, pdataFunctions = pdataFns, hasRelocations = relocSize > 0,
            tlsCallbacks = tlsCount, subsystems = needs, protectionHints = hints,
        )
    }

    /** Entropi Shannon (bit/byte) dari sampel tersebar; null bila section kosong. */
    internal fun entropy(src: RandomAccessSource, raw: Long, rawSize: Long, fileSize: Long, chunks: Int, chunkSize: Int): Double? {
        val size = minOf(rawSize, fileSize - raw)
        if (raw <= 0 || size <= 0) return null
        val counts = LongArray(256)
        var total = 0L
        val n = if (size <= chunkSize.toLong() * chunks) 1 else chunks
        val step = if (n == 1) 0L else (size - chunkSize) / (n - 1)
        for (i in 0 until n) {
            val off = raw + i * step
            val len = if (n == 1) size.coerceAtMost(chunkSize.toLong() * chunks).toInt() else chunkSize
            val b = src.read(off, len)
            for (x in b) counts[x.toInt() and 0xff]++
            total += b.size
        }
        if (total == 0L) return null
        var h = 0.0
        for (c in counts) if (c > 0) { val p = c.toDouble() / total; h -= p * ln(p) / ln(2.0) }
        return h
    }
}
