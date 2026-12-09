package com.narutostorm.cm.game

import android.content.Context
import android.net.Uri
import android.provider.DocumentsContract
import android.provider.DocumentsContract.Document
import com.narutostorm.cm.core.AppLog
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.JsonStore
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.UiMessages
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import kotlinx.serialization.builtins.nullable
import java.io.File
import java.io.FileInputStream
import java.nio.ByteBuffer
import kotlin.coroutines.cancellation.CancellationException
import kotlin.coroutines.coroutineContext

data class ScanProgress(val dirs: Int = 0, val files: Int = 0, val bytes: Long = 0, val current: String = "", val phase: String = "Menelusuri folder")

sealed interface ScanState {
    data object Idle : ScanState
    data class Running(val progress: ScanProgress) : ScanState
    data class Done(val result: ScanResult) : ScanState
    data class Cancelled(val progress: ScanProgress) : ScanState
    data class Failed(val message: String) : ScanState
}

/**
 * Pemindaian folder game (rekursif) melalui SAF. Hanya membaca metadata dan header EXE.
 * Berjalan di scope aplikasi sehingga tetap lanjut saat Activity dibuat ulang / masuk background.
 */
class ScanRepository(
    private val context: Context,
    paths: AppPaths,
    private val scope: CoroutineScope,
    private val messages: UiMessages,
) {
    private val fullStore = JsonStore(File(paths.scan, "last_scan.json"), ScanResult.serializer().nullable) { null }
    private val _state = MutableStateFlow<ScanState>(ScanState.Idle)
    val state: StateFlow<ScanState> = _state
    private val _last = MutableStateFlow<ScanResult?>(null)
    /** Hasil scan terakhir yang berhasil (dipulihkan dari disk saat aplikasi dibuka). */
    val lastResult: StateFlow<ScanResult?> = _last
    private val _loaded = MutableStateFlow(false)
    /** true setelah hasil scan tersimpan selesai dibaca dari disk. */
    val loaded: StateFlow<Boolean> = _loaded
    private var job: Job? = null

    init {
        scope.launch(Dispatchers.IO) {
            _last.value = runCatching { fullStore.load() }.getOrNull()
            _loaded.value = true
        }
    }

    val isRunning get() = job?.isActive == true

    fun start(treeUri: Uri) {
        if (isRunning) return
        job = scope.launch(Dispatchers.IO) {
            _state.value = ScanState.Running(ScanProgress())
            try {
                val result = scan(treeUri)
                try {
                    fullStore.save(result)
                } catch (e: Exception) {
                    messages.post("Hasil scan tidak tersimpan: ${StorageErrors.friendly(e)}")
                }
                _last.value = result
                _state.value = ScanState.Done(result)
                AppLog.i("Scan", "Selesai: ${result.totalFiles} file, status=${result.status}")
            } catch (e: CancellationException) {
                val p = (_state.value as? ScanState.Running)?.progress ?: ScanProgress()
                _state.value = ScanState.Cancelled(p)
                AppLog.i("Scan", "Dibatalkan pengguna")
                throw e
            } catch (e: Exception) {
                val msg = StorageErrors.friendly(e)
                _state.value = ScanState.Failed(msg)
                AppLog.e("Scan", "Gagal: $msg", e)
            }
        }
    }

    fun cancel() {
        job?.cancel()
    }

    private suspend fun scan(tree: Uri): ScanResult {
        val started = System.currentTimeMillis()
        val cr = context.contentResolver
        val rootId = DocumentsContract.getTreeDocumentId(tree)
        val rootLabel = GameFolderRepository.labelFor(rootId)
        val files = ArrayList<ScanFile>()
        val exeDocs = ArrayList<Pair<String, Pair<String, Long>>>() // path -> (docId, size)
        var steamAppId: String? = null
        val warnings = ArrayList<String>()
        var dirs = 0
        var fileCount = 0
        var bytes = 0L
        var truncated = false
        val stack = ArrayDeque<Triple<String, String, Int>>() // docId, relPath, depth
        stack.addLast(Triple(rootId, "", 0))
        val cols = arrayOf(Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED)
        var lastEmit = 0L
        while (stack.isNotEmpty()) {
            coroutineContext.ensureActive()
            val (docId, rel, depth) = stack.removeLast()
            dirs++
            val childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(tree, docId)
            val cursor = cr.query(childrenUri, cols, null, null, null)
            if (cursor == null) {
                if (depth == 0) throw java.io.FileNotFoundException("Folder root tidak dapat dibaca")
                warnings += "Tidak dapat membaca folder: /$rel"
                continue
            }
            cursor.use { c ->
                while (c.moveToNext()) {
                    val id = c.getString(0) ?: continue
                    val name = c.getString(1) ?: id.substringAfterLast('/')
                    val mime = c.getString(2)
                    val path = if (rel.isEmpty()) name else "$rel/$name"
                    if (mime == Document.MIME_TYPE_DIR) {
                        if (depth >= MAX_DEPTH) warnings += "Kedalaman folder dibatasi pada /$path"
                        else stack.addLast(Triple(id, path, depth + 1))
                        continue
                    }
                    val size = if (c.isNull(3)) 0L else c.getLong(3)
                    val mod = if (c.isNull(4)) 0L else c.getLong(4)
                    val cat = FileCategory.of(name)
                    bytes += size
                    fileCount++
                    if (files.size < MAX_FILES) files += ScanFile(path, size, mod, cat) else truncated = true
                    if (cat == FileCategory.EXECUTABLE) exeDocs += path to (id to size)
                    if (name.equals("steam_appid.txt", true) && size in 1..64) {
                        steamAppId = runCatching {
                            cr.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, id))?.use { it.readBytes().decodeToString().trim() }
                        }.getOrNull()?.takeIf { it.all(Char::isDigit) }
                    }
                }
            }
            val now = System.currentTimeMillis()
            if (now - lastEmit > 120) {
                lastEmit = now
                _state.value = ScanState.Running(ScanProgress(dirs, fileCount, bytes, "/$rel"))
            }
        }

        // Analisis header EXE (maks. 24 file, terbesar dahulu).
        val exes = ArrayList<ExeInfo>()
        val toInspect = exeDocs.sortedByDescending { it.second.second }.take(MAX_EXE_INSPECT)
        toInspect.forEachIndexed { i, (path, info) ->
            coroutineContext.ensureActive()
            _state.value = ScanState.Running(ScanProgress(dirs, fileCount, bytes, path, "Membaca header EXE ${i + 1}/${toInspect.size}"))
            exes += inspectExe(tree, info.first, path, info.second)
        }
        if (exeDocs.size > MAX_EXE_INSPECT) warnings += "${exeDocs.size - MAX_EXE_INSPECT} EXE lain tidak diperiksa headernya"
        if (truncated) warnings += "Daftar file dipotong pada $MAX_FILES entri (total tetap dihitung: $fileCount)"

        val main = ScanAnalysis.pickMainExe(exes)
        val version = main?.pe?.bestVersion
        var readiness: ExeReadiness? = null
        var readinessError: String? = null
        if (main != null) {
            coroutineContext.ensureActive()
            _state.value = ScanState.Running(ScanProgress(dirs, fileCount, bytes, main.path, "Analisis kesiapan runtime: ${main.path}"))
            val doc = exeDocs.firstOrNull { it.first == main.path }?.second?.first
            try {
                readiness = doc?.let { withSource(tree, it) { src, size -> ExeReadinessAnalyzer.analyze(main.path, src, if (main.size > 0) main.size else size) } }
            } catch (e: Exception) {
                readinessError = e.message ?: e.javaClass.simpleName
            }
        }
        return ScanResult(
            treeUri = tree.toString(),
            rootLabel = rootLabel,
            startedAt = started,
            durationMs = System.currentTimeMillis() - started,
            totalFiles = fileCount,
            totalDirs = dirs,
            totalBytes = bytes,
            categories = ScanAnalysis.categorize(files),
            executables = exes,
            mainExeCandidate = main?.path,
            detectedVersion = version,
            versionSource = when {
                version == null -> null
                main?.pe?.strings?.containsKey("ProductVersion") == true -> "ProductVersion (resource EXE)"
                else -> "VS_FIXEDFILEINFO (resource EXE)"
            },
            productName = main?.pe?.productName,
            steamAppId = steamAppId,
            warnings = warnings,
            truncated = truncated,
            status = ScanAnalysis.status(fileCount, exes),
            files = files,
            readiness = readiness,
            readinessError = readinessError,
        )
    }

    private fun <T> withSource(tree: Uri, docId: String, block: (RandomAccessSource, Long) -> T): T? {
        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, docId)
        return context.contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
            FileInputStream(pfd.fileDescriptor).channel.use { ch ->
                val src = RandomAccessSource { off, n ->
                    val buf = ByteBuffer.allocate(n)
                    var pos = off
                    while (buf.hasRemaining()) {
                        val r = ch.read(buf, pos)
                        if (r <= 0) break
                        pos += r
                    }
                    buf.array().copyOf(buf.position())
                }
                block(src, ch.size())
            }
        }
    }

    private fun inspectExe(tree: Uri, docId: String, path: String, size: Long): ExeInfo {
        val uri = DocumentsContract.buildDocumentUriUsingTree(tree, docId)
        return try {
            context.contentResolver.openFileDescriptor(uri, "r")?.use { pfd ->
                FileInputStream(pfd.fileDescriptor).channel.use { ch ->
                    val src = RandomAccessSource { off, n ->
                        val buf = ByteBuffer.allocate(n)
                        var pos = off
                        while (buf.hasRemaining()) {
                            val r = ch.read(buf, pos)
                            if (r <= 0) break
                            pos += r
                        }
                        buf.array().copyOf(buf.position())
                    }
                    ExeInfo(path, size, PeParser.parse(src, if (size > 0) size else ch.size()))
                }
            } ?: ExeInfo(path, size, error = "Tidak dapat dibuka")
        } catch (e: PeFormatException) {
            ExeInfo(path, size, error = e.message)
        } catch (e: Exception) {
            ExeInfo(path, size, error = StorageErrors.friendly(e))
        }
    }

    companion object {
        const val MAX_DEPTH = 32
        const val MAX_FILES = 200_000
        const val MAX_EXE_INSPECT = 24
    }
}

