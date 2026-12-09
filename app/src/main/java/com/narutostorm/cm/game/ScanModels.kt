package com.narutostorm.cm.game

import kotlinx.serialization.Serializable

enum class FileCategory(val label: String) {
    EXECUTABLE("Executable (.exe)"),
    LIBRARY("Library (.dll)"),
    GAME_DATA("Data game (cpk/xfbin/pak)"),
    VIDEO("Video"),
    AUDIO("Audio"),
    CONFIG("Konfigurasi/teks"),
    SAVE("Save"),
    OTHER("Lainnya");

    companion object {
        private val map: Map<String, FileCategory> = buildMap {
            put("exe", EXECUTABLE)
            put("dll", LIBRARY)
            listOf("cpk", "xfbin", "pak", "dat", "bin", "arc", "ucas", "utoc", "pck").forEach { put(it, GAME_DATA) }
            listOf("usm", "bk2", "mp4", "wmv", "webm", "avi").forEach { put(it, VIDEO) }
            listOf("awb", "acb", "wem", "bnk", "ogg", "wav", "mp3").forEach { put(it, AUDIO) }
            listOf("ini", "cfg", "json", "xml", "txt", "vdf", "acf", "toml", "log").forEach { put(it, CONFIG) }
            listOf("sav", "save").forEach { put(it, SAVE) }
        }

        fun of(name: String): FileCategory {
            val dot = name.lastIndexOf('.')
            if (dot < 0 || dot == name.length - 1) return OTHER
            return map[name.substring(dot + 1).lowercase()] ?: OTHER
        }
    }
}

@Serializable
data class CategoryStat(val count: Int, val bytes: Long)

@Serializable
data class ScanFile(val path: String, val size: Long, val modified: Long, val category: FileCategory)

@Serializable
data class ExeInfo(val path: String, val size: Long, val pe: PeInfo? = null, val error: String? = null)

enum class GameFileStatus(val label: String) {
    FOLDER_EMPTY("Folder kosong"),
    NO_EXECUTABLE("File EXE game tidak ditemukan"),
    FILES_FOUND("File ditemukan — kompatibilitas belum diverifikasi"),
}

@Serializable
data class ScanResult(
    val treeUri: String,
    val rootLabel: String,
    val startedAt: Long,
    val durationMs: Long,
    val totalFiles: Int,
    val totalDirs: Int,
    val totalBytes: Long,
    val categories: Map<FileCategory, CategoryStat>,
    val executables: List<ExeInfo>,
    val mainExeCandidate: String? = null,
    val detectedVersion: String? = null,
    val versionSource: String? = null,
    val productName: String? = null,
    val steamAppId: String? = null,
    val warnings: List<String> = emptyList(),
    val truncated: Boolean = false,
    val status: GameFileStatus,
    val files: List<ScanFile> = emptyList(),
    /** Analisis kesiapan runtime native untuk EXE utama (petunjuk, bukan klaim kompatibilitas). */
    val readiness: ExeReadiness? = null,
    val readinessError: String? = null,
) {
    fun summary(): ScanResult = copy(files = emptyList())
}

/** Analisis murni (dapat diuji tanpa Android). */
object ScanAnalysis {
    private val helperPatterns = listOf(
        "unins", "setup", "install", "crash", "redist", "vc_", "vcredist", "dxsetup", "dxwebsetup",
        "easyanticheat", "eac", "dotnet", "ue4prereq", "cleanup", "touchup", "report",
    )

    fun isHelperExe(path: String): Boolean {
        val n = path.substringAfterLast('/').lowercase()
        return helperPatterns.any { n.contains(it) }
    }

    /**
     * Kandidat EXE utama: PE GUI x86-64 terbesar yang bukan alat bantu/installer.
     * Ini hanya penanda inventaris, BUKAN bukti kompatibilitas.
     */
    fun pickMainExe(exes: List<ExeInfo>): ExeInfo? =
        exes.filter { it.pe != null && !it.pe.isDll && it.pe.subsystem == "Windows GUI" && !isHelperExe(it.path) }
            .maxByOrNull { it.size }
            ?: exes.filter { it.pe != null && !isHelperExe(it.path) }.maxByOrNull { it.size }

    fun status(totalFiles: Int, exes: List<ExeInfo>): GameFileStatus = when {
        totalFiles == 0 -> GameFileStatus.FOLDER_EMPTY
        exes.none { it.pe != null && !it.pe.isDll } -> GameFileStatus.NO_EXECUTABLE
        else -> GameFileStatus.FILES_FOUND
    }

    fun categorize(files: List<ScanFile>): Map<FileCategory, CategoryStat> =
        files.groupBy { it.category }.mapValues { (_, l) -> CategoryStat(l.size, l.sumOf { it.size }) }
}
