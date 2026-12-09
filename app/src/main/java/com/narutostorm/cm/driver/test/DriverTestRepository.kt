package com.narutostorm.cm.driver.test

import android.content.Context
import android.content.Intent
import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.AtomicFiles
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.driver.DriverRepository
import com.narutostorm.cm.driver.InstalledDriver
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.jsonObject
import java.io.File

data class DriverTestSummary(
    val runId: String,
    val file: File,
    val timestamp: Long,
    val driverName: String,
    val passed: Boolean,
    val offscreenPassed: Boolean,
    val onscreenPassed: Boolean,
    val deviceName: String?,
    val apiVersion: String?,
    val driverVersion: String?,
    val driverInfo: String?,
    val gpuMs: Double?,
    val submitMs: Double?,
    val avgFps: Double?,
    val frameP95: Double?,
    val error: String?,
    val cancelReason: String?,
    val features: Map<String, Boolean>,
    val extensionCount: Int,
)

class DriverTestRepository(private val context: Context, private val paths: AppPaths) {
    private val _results = MutableStateFlow<List<DriverTestSummary>>(emptyList())
    val results: StateFlow<List<DriverTestSummary>> = _results

    fun newRunIntent(driver: InstalledDriver?, durationMs: Int = 6000): Pair<String, Intent> {
        val runId = "run-" + Format.stamp() + "-" + (driver?.id?.take(12) ?: DriverRepository.SYSTEM_ID)
        val i = Intent(context, DriverTestActivity::class.java)
            .putExtra(DriverTestActivity.EXTRA_RUN_ID, runId)
            .putExtra(DriverTestActivity.EXTRA_OUT_DIR, paths.driverTests.absolutePath)
            .putExtra(DriverTestActivity.EXTRA_DURATION_MS, durationMs)
        if (driver == null) {
            i.putExtra(DriverTestActivity.EXTRA_MODE, "system")
                .putExtra(DriverTestActivity.EXTRA_DRIVER_ID, DriverRepository.SYSTEM_ID)
                .putExtra(DriverTestActivity.EXTRA_DRIVER_NAME, DriverRepository.SYSTEM_NAME)
        } else {
            i.putExtra(DriverTestActivity.EXTRA_MODE, "adrenotools")
                .putExtra(DriverTestActivity.EXTRA_DRIVER_ID, driver.id)
                .putExtra(DriverTestActivity.EXTRA_DRIVER_NAME, "${driver.meta.name} ${driver.meta.driverVersion}")
                .putExtra(DriverTestActivity.EXTRA_DRIVER_DIR, File(paths.drivers, driver.id).absolutePath + "/")
                .putExtra(DriverTestActivity.EXTRA_LIB, driver.meta.libraryName)
        }
        return runId to i
    }

    /** Dipanggil setelah proses uji kembali. Jika hasil tidak ada, dicatat sebagai crash/berhenti. */
    suspend fun onRunFinished(runId: String, driverName: String) = withContext(Dispatchers.IO) {
        val res = File(paths.driverTests, "$runId.json")
        if (!res.exists()) {
            val log = File(paths.driverTests, "$runId.log")
            val steps = if (log.exists()) log.readLines().takeLast(12) else emptyList()
            val obj = JsonObject(mapOf(
                "runId" to JsonPrimitive(runId),
                "synthetic" to JsonPrimitive(true),
                "label" to JsonPrimitive("Pengujian sintetis — tidak mewakili performa Storm Connections"),
                "timestamp" to JsonPrimitive(System.currentTimeMillis()),
                "driverName" to JsonPrimitive(driverName),
                "passed" to JsonPrimitive(false),
                "stage" to JsonPrimitive("crash"),
                "error" to JsonPrimitive("Proses uji berhenti tanpa hasil (kemungkinan driver crash). Langkah terakhir: ${steps.lastOrNull() ?: "-"}"),
                "lastSteps" to JsonArray(steps.map(::JsonPrimitive)),
            ))
            runCatching { AtomicFiles.writeText(res, AppJson.encodeToString(JsonObject.serializer(), obj)) }
        }
        reload()
    }

    suspend fun reload() = withContext(Dispatchers.IO) {
        _results.value = paths.driverTests.listFiles { f -> f.name.endsWith(".json") }.orEmpty()
            .mapNotNull { f -> runCatching { summarize(f, AppJson.parseToJsonElement(f.readText()).jsonObject) }.getOrNull() }
            .sortedByDescending { it.timestamp }
    }

    suspend fun clear() = withContext(Dispatchers.IO) {
        paths.driverTests.listFiles().orEmpty().forEach { it.delete() }
        reload()
    }

    companion object {
        private fun JsonElement?.str(): String? = (this as? JsonPrimitive)?.takeIf { it.isString }?.content
        private fun JsonElement?.dbl(): Double? = (this as? JsonPrimitive)?.content?.toDoubleOrNull()
        private fun JsonElement?.bool(): Boolean = (this as? JsonPrimitive)?.content == "true"
        private fun JsonElement?.obj(): JsonObject? = this as? JsonObject

        fun summarize(f: File, o: JsonObject): DriverTestSummary {
            val dev = o["device"].obj()
            val off = o["offscreen"].obj()
            val on = o["onscreen"].obj()
            val err = o["error"].str() ?: off?.get("error").str() ?: on?.get("error").str()
            return DriverTestSummary(
                runId = o["runId"].str() ?: f.nameWithoutExtension,
                file = f,
                timestamp = o["timestamp"].dbl()?.toLong() ?: f.lastModified(),
                driverName = o["driverName"].str() ?: "?",
                passed = o["passed"].bool(),
                offscreenPassed = o["offscreenPassed"].bool(),
                onscreenPassed = o["onscreenPassed"].bool(),
                deviceName = dev?.get("deviceName").str(),
                apiVersion = dev?.get("apiVersion").str(),
                driverVersion = dev?.get("driverVersionDecoded").str(),
                driverInfo = listOfNotNull(dev?.get("driverName").str(), dev?.get("driverInfo").str()).joinToString(" · ").ifEmpty { null },
                gpuMs = off?.get("gpuTimestampMs").obj()?.get("avgMs").dbl(),
                submitMs = off?.get("submitToFenceMs").obj()?.get("avgMs").dbl(),
                avgFps = on?.get("avgFps").dbl(),
                frameP95 = on?.get("frameTimeMs").obj()?.get("p95Ms").dbl(),
                error = err,
                cancelReason = o["cancelReason"].str(),
                features = dev?.get("features").obj()?.mapValues { it.value.bool() }.orEmpty(),
                extensionCount = (dev?.get("deviceExtensions") as? JsonArray)?.size ?: 0,
            )
        }
    }
}
