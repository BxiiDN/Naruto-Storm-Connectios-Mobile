package com.narutostorm.cm.diagnostics

import android.app.ActivityManager
import android.content.Context
import android.content.pm.PackageManager
import android.hardware.display.DisplayManager
import android.net.Uri
import android.os.Build
import android.os.StatFs
import android.view.Display
import com.narutostorm.cm.BuildConfig
import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.core.AppLog
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.AtomicFiles
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.core.StorageException
import com.narutostorm.cm.gamepad.InputTestSummary
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import java.io.File
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

/** Pengumpul informasi diagnostik (lokal, offline). */
class DiagnosticsRepository(private val context: Context, private val paths: AppPaths) {

    fun appInfo(): Map<String, String> = linkedMapOf(
        "Aplikasi" to "NarutoStorm CM",
        "Versi" to "${BuildConfig.VERSION_NAME} (${BuildConfig.VERSION_CODE})",
        "Build" to BuildConfig.BUILD_TYPE,
        "Package" to context.packageName,
        "Artwork resmi" to if (BuildConfig.HAS_OFFICIAL_ARTWORK) "disertakan (lokal)" else "pengganti",
    )

    fun deviceInfo(): Map<String, String> {
        val am = context.getSystemService(ActivityManager::class.java)
        val mem = ActivityManager.MemoryInfo().also { am.getMemoryInfo(it) }
        val stat = StatFs(context.filesDir.absolutePath)
        val display = context.getSystemService(DisplayManager::class.java).getDisplay(Display.DEFAULT_DISPLAY)
        val mode = display?.mode
        val pm = context.packageManager
        val features: Array<android.content.pm.FeatureInfo> = runCatching<Array<android.content.pm.FeatureInfo>?> { pm.systemAvailableFeatures }.getOrNull() ?: emptyArray()
        val vkVersion = features.firstOrNull { it.name == PackageManager.FEATURE_VULKAN_HARDWARE_VERSION }?.version
        val vkLevel = features.firstOrNull { it.name == PackageManager.FEATURE_VULKAN_HARDWARE_LEVEL }?.version
        val m = linkedMapOf(
            "Perangkat" to "${Build.MANUFACTURER} ${Build.MODEL}",
            "Codename" to Build.DEVICE + if (Build.DEVICE.equals("pipa", true)) " (Xiaomi Pad 6 — target)" else "",
            "Produk/Board" to "${Build.PRODUCT} / ${Build.BOARD} / ${Build.HARDWARE}",
            "Android" to "${Build.VERSION.RELEASE} (API ${Build.VERSION.SDK_INT}), patch ${Build.VERSION.SECURITY_PATCH}",
            "ABI" to Build.SUPPORTED_ABIS.joinToString(),
            "Kernel" to (System.getProperty("os.version") ?: "-"),
            "RAM" to "${Format.bytes(mem.totalMem)} (tersedia ${Format.bytes(mem.availMem)})",
            "Penyimpanan internal" to "${Format.bytes(stat.availableBytes)} bebas dari ${Format.bytes(stat.totalBytes)}",
            "Layar" to (mode?.let { "${it.physicalWidth}×${it.physicalHeight} @ ${"%.0f".format(it.refreshRate)} Hz, ${context.resources.displayMetrics.densityDpi} dpi" } ?: "-"),
            "OpenGL ES" to am.deviceConfigurationInfo.glEsVersion,
            "Vulkan (fitur sistem)" to (vkVersion?.let { "${it shr 22}.${(it shr 12) and 0x3ff}.${it and 0xfff}" } ?: "tidak dilaporkan") +
                (vkLevel?.let { ", level $it" } ?: ""),
        )
        if (Build.VERSION.SDK_INT >= 31) m["SoC"] = "${Build.SOC_MANUFACTURER} ${Build.SOC_MODEL}"
        return m
    }

    fun saveInputSummary(s: InputTestSummary): File {
        val f = File(paths.inputTests, "input-${Format.stamp()}.json")
        AtomicFiles.writeText(f, AppJson.encodeToString(InputTestSummary.serializer(), s))
        // Simpan maksimal 20 hasil terakhir.
        paths.inputTests.listFiles().orEmpty().sortedByDescending { it.name }.drop(20).forEach { it.delete() }
        return f
    }

    fun latestInputSummary(): Pair<File, String>? =
        paths.inputTests.listFiles { f -> f.name.endsWith(".json") }.orEmpty().maxByOrNull { it.name }?.let { it to it.readText() }

    fun buildReport(extra: Map<String, JsonElement>): JsonObject {
        fun obj(m: Map<String, String>) = JsonObject(m.mapValues { JsonPrimitive(it.value) })
        return JsonObject(buildMap {
            put("generatedAt", JsonPrimitive(System.currentTimeMillis()))
            put("note", JsonPrimitive("Laporan diagnostik lokal NarutoStorm CM. Hasil uji driver adalah pengujian sintetis."))
            put("app", obj(appInfo()))
            put("device", obj(deviceInfo()))
            putAll(extra)
        })
    }

    /** Ekspor ZIP berisi laporan + inventaris scan + hasil tes input/driver + log + konfigurasi. */
    suspend fun export(out: Uri, report: JsonObject): String = withContext(Dispatchers.IO) {
        var count = 0
        val os = context.contentResolver.openOutputStream(out, "wt") ?: throw StorageException("Tujuan ekspor tidak dapat ditulis")
        ZipOutputStream(os).use { z ->
            fun add(name: String, bytes: ByteArray) {
                z.putNextEntry(ZipEntry(name)); z.write(bytes); z.closeEntry(); count++
            }
            fun addFile(name: String, f: File) { if (f.isFile) add(name, f.readBytes()) }
            add("report.json", AppJson.encodeToString(JsonObject.serializer(), report).toByteArray())
            addFile("scan_inventory.json", File(paths.scan, "last_scan.json"))
            paths.driverTests.listFiles().orEmpty().forEach { addFile("driver_tests/${it.name}", it) }
            paths.inputTests.listFiles().orEmpty().forEach { addFile("input_tests/${it.name}", it) }
            paths.config.listFiles { f -> f.name.endsWith(".json") }.orEmpty().forEach { addFile("config/${it.name}", it) }
            addFile("runtime/launch_config.json", File(paths.runtime, "launch_config.json"))
            AppLog.files().forEach { addFile("logs/${it.name}", it) }
        }
        AppLog.i("Diag", "Diagnostik diekspor ($count file)")
        "Diagnostik diekspor ($count file)."
    }
}
