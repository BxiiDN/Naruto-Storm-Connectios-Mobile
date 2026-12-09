package com.narutostorm.cm.core

import android.content.Context
import android.net.Uri
import android.provider.OpenableColumns

data class UriMeta(val name: String, val size: Long)

fun Context.uriMeta(uri: Uri): UriMeta {
    var name = uri.lastPathSegment?.substringAfterLast('/') ?: "file"
    var size = -1L
    runCatching {
        contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE), null, null, null)?.use { c ->
            if (c.moveToFirst()) {
                c.getString(0)?.let { name = it }
                if (!c.isNull(1)) size = c.getLong(1)
            }
        }
    }
    return UriMeta(name, size)
}
