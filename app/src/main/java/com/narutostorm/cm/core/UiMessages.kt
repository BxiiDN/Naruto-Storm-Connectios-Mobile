package com.narutostorm.cm.core

import kotlinx.coroutines.channels.BufferOverflow
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow

/** Pesan singkat (snackbar) dari repositori ke UI. */
class UiMessages {
    private val _flow = MutableSharedFlow<String>(extraBufferCapacity = 16, onBufferOverflow = BufferOverflow.DROP_OLDEST)
    val flow: SharedFlow<String> = _flow
    fun post(msg: String) {
        _flow.tryEmit(msg)
    }
}
