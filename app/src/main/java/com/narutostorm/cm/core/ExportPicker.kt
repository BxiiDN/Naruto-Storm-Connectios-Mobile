package com.narutostorm.cm.core

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract
import androidx.activity.result.contract.ActivityResultContracts

/**
 * Dialog "simpan sebagai" yang dibuka di folder Download, bukan lokasi terakhir.
 * Tanpa ini DocumentsUI membuka folder yang terakhir dipakai, yaitu folder game (NSConnection),
 * sehingga ekspor launcher tercampur dengan file game.
 */
class CreateDocumentInDownloads(mimeType: String) : ActivityResultContracts.CreateDocument(mimeType) {
    override fun createIntent(context: Context, input: String): Intent =
        super.createIntent(context, input).putExtra(DocumentsContract.EXTRA_INITIAL_URI, DOWNLOADS)

    companion object {
        val DOWNLOADS: Uri = DocumentsContract.buildDocumentUri(
            "com.android.externalstorage.documents", "primary:Download",
        )
    }
}
