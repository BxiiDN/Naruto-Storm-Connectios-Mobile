package com.narutostorm.cm.game

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract
import com.narutostorm.cm.core.AppLog
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.JsonStore
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.UiMessages
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.serialization.Serializable
import java.io.File

@Serializable
data class GameFolderConfig(val treeUri: String? = null, val label: String? = null, val grantedAt: Long = 0)

enum class FolderAccess(val label: String) {
    NOT_SELECTED("Folder game belum dipilih"),
    OK("Akses folder aktif"),
    REVOKED("Izin folder dicabut — pilih ulang folder"),
    MISSING("Folder tidak ditemukan — mungkin dipindahkan atau dihapus"),
}

data class FolderState(
    val config: GameFolderConfig = GameFolderConfig(),
    val access: FolderAccess = FolderAccess.NOT_SELECTED,
    val isExpectedPath: Boolean = false,
    val detail: String? = null,
)

/**
 * Akses folder game melalui Storage Access Framework (hanya-baca).
 * Launcher tidak pernah menulis, mengubah, atau menghapus file game.
 */
class GameFolderRepository(private val context: Context, paths: AppPaths, private val messages: UiMessages) {
    private val store = JsonStore(File(paths.config, "game_folder.json"), GameFolderConfig.serializer()) { GameFolderConfig() }
    private val _state = MutableStateFlow(FolderState(config = store.load()))
    val state: StateFlow<FolderState> = _state

    val treeUri: Uri? get() = _state.value.config.treeUri?.let(Uri::parse)

    fun initialPickerUri(): Uri = DocumentsContract.buildDocumentUri(EXTERNAL_AUTHORITY, EXPECTED_DOC_ID)

    fun onTreePicked(uri: Uri) {
        val cr = context.contentResolver
        try {
            cr.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION)
        } catch (e: SecurityException) {
            messages.post("Izin folder tidak dapat disimpan: ${e.message}")
            AppLog.e("Folder", "takePersistableUriPermission gagal", e)
            return
        }
        // Lepas izin lama yang tidak dipakai lagi.
        cr.persistedUriPermissions.filter { it.uri != uri }.forEach {
            runCatching { cr.releasePersistableUriPermission(it.uri, Intent.FLAG_GRANT_READ_URI_PERMISSION) }
        }
        val docId = DocumentsContract.getTreeDocumentId(uri)
        val cfg = GameFolderConfig(uri.toString(), labelFor(docId), System.currentTimeMillis())
        try {
            store.save(cfg)
        } catch (e: Exception) {
            messages.post("Pilihan folder gagal disimpan: ${StorageErrors.friendly(e)}")
        }
        AppLog.i("Folder", "Folder dipilih: ${cfg.label}")
        refresh(cfg)
    }

    fun forget() {
        treeUri?.let { u -> runCatching { context.contentResolver.releasePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION) } }
        runCatching { store.save(GameFolderConfig()) }
        _state.value = FolderState()
    }

    /** Memeriksa ulang izin & keberadaan folder (dipanggil saat aplikasi kembali ke depan). */
    fun refresh(cfg: GameFolderConfig = _state.value.config): FolderState {
        val uriStr = cfg.treeUri
        val st = if (uriStr == null) {
            FolderState(cfg, FolderAccess.NOT_SELECTED)
        } else {
            val uri = Uri.parse(uriStr)
            val docId = runCatching { DocumentsContract.getTreeDocumentId(uri) }.getOrNull()
            val expected = docId.equals(EXPECTED_DOC_ID, ignoreCase = true)
            val granted = context.contentResolver.persistedUriPermissions.any { it.uri == uri && it.isReadPermission }
            when {
                !granted -> FolderState(cfg, FolderAccess.REVOKED, expected)
                !rootExists(uri, docId) -> FolderState(cfg, FolderAccess.MISSING, expected)
                else -> FolderState(cfg, FolderAccess.OK, expected,
                    if (expected) null else "Folder berbeda dari ${EXPECTED_PATH}")
            }
        }
        if (st.access != _state.value.access && st.access != FolderAccess.OK && uriStr != null) {
            AppLog.w("Folder", "Status folder: ${st.access}")
        }
        _state.value = st
        return st
    }

    private fun rootExists(tree: Uri, docId: String?): Boolean {
        if (docId == null) return false
        val doc = DocumentsContract.buildDocumentUriUsingTree(tree, docId)
        return try {
            context.contentResolver.query(doc, arrayOf(DocumentsContract.Document.COLUMN_DOCUMENT_ID), null, null, null)?.use { it.moveToFirst() } ?: false
        } catch (e: Exception) {
            false
        }
    }

    companion object {
        const val EXTERNAL_AUTHORITY = "com.android.externalstorage.documents"
        const val EXPECTED_DOC_ID = "primary:NSConnection"
        const val EXPECTED_PATH = "/storage/emulated/0/NSConnection"

        fun labelFor(docId: String?): String {
            if (docId == null) return "?"
            val volume = docId.substringBefore(':')
            val path = docId.substringAfter(':', "")
            return if (volume == "primary") "/storage/emulated/0/$path".trimEnd('/') else "/storage/$volume/$path".trimEnd('/')
        }
    }
}
