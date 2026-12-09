package com.narutostorm.cm.core

import android.util.Log
import java.io.File

/** Log aplikasi: logcat + file berputar (dipakai pada ekspor diagnostik). */
object AppLog {
    private const val MAX_BYTES = 512 * 1024
    @Volatile private var file: File? = null
    private val lock = Any()

    fun init(dir: File) {
        dir.mkdirs()
        file = File(dir, "app_log.txt")
    }

    fun i(tag: String, msg: String) = write("I", tag, msg, null)
    fun w(tag: String, msg: String, t: Throwable? = null) = write("W", tag, msg, t)
    fun e(tag: String, msg: String, t: Throwable? = null) = write("E", tag, msg, t)

    private fun write(level: String, tag: String, msg: String, t: Throwable?) {
        try {
            when (level) {
                "E" -> Log.e("NSCM/$tag", msg, t)
                "W" -> Log.w("NSCM/$tag", msg, t)
                else -> Log.i("NSCM/$tag", msg)
            }
        } catch (_: RuntimeException) {
            // android.util.Log tidak tersedia pada unit test JVM.
        }
        val f = file ?: return
        synchronized(lock) {
            try {
                if (f.length() > MAX_BYTES) {
                    val old = File(f.parentFile, "app_log.1.txt")
                    old.delete()
                    f.renameTo(old)
                }
                f.appendText("${Format.stamp()} $level/$tag: $msg${t?.let { " | " + it.javaClass.simpleName + ": " + it.message } ?: ""}\n")
            } catch (_: Exception) {
                // Penyimpanan penuh: log file dilewati, logcat tetap ada.
            }
        }
    }

    fun files(): List<File> = file?.parentFile?.listFiles { f -> f.name.startsWith("app_log") }?.toList().orEmpty()
}
