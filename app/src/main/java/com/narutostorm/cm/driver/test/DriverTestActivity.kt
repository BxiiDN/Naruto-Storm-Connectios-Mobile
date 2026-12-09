package com.narutostorm.cm.driver.test

import android.app.Activity
import android.graphics.Color
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.Process
import android.view.Gravity
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.ViewGroup
import android.view.WindowManager
import android.widget.FrameLayout
import android.widget.TextView
import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.core.AtomicFiles
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.jsonObject
import java.io.File
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

/**
 * Scene uji grafis SINTETIS. Berjalan di proses terpisah (:drivertest) agar crash driver
 * tidak menghentikan launcher. Hasil ditulis ke file JSON lalu proses diakhiri.
 */
class DriverTestActivity : Activity(), SurfaceHolder.Callback {
    private lateinit var status: TextView
    private val surfaceReady = CountDownLatch(1)
    @Volatile private var holder: SurfaceHolder? = null
    @Volatile private var cancelReason: String? = null
    private var worker: Thread? = null

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        val root = FrameLayout(this)
        val sv = SurfaceView(this)
        sv.holder.addCallback(this)
        root.addView(sv, FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT))
        status = TextView(this).apply {
            setTextColor(Color.WHITE)
            setBackgroundColor(0xB0000000.toInt())
            textSize = 15f
            setPadding(32, 24, 32, 24)
            text = "PENGUJIAN SINTETIS — bukan performa game\nMemuat driver…"
        }
        root.addView(status, FrameLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.TOP or Gravity.START))
        setContentView(root)
        if (savedInstanceState == null) startWorker()
        else finishWith(null) // Dibuat ulang (mis. rotasi): uji tidak diulang.
    }

    private fun setStatus(s: String) = runOnUiThread { status.text = "PENGUJIAN SINTETIS — bukan performa game\n$s" }

    private fun startWorker() {
        val runId = intent.getStringExtra(EXTRA_RUN_ID) ?: return finishWith(null)
        val dir = File(intent.getStringExtra(EXTRA_OUT_DIR) ?: return finishWith(null))
        val mode = intent.getStringExtra(EXTRA_MODE) ?: "system"
        val duration = intent.getIntExtra(EXTRA_DURATION_MS, 6000)
        worker = Thread({
            val started = System.currentTimeMillis()
            val logFile = File(dir, "$runId.log")
            var probe: JsonObject
            var onscreen: JsonElement? = null
            try {
                probe = parse(
                    NativeVkTest.nativeProbe(
                        mode, intent.getStringExtra(EXTRA_DRIVER_DIR), intent.getStringExtra(EXTRA_LIB),
                        applicationInfo.nativeLibraryDir, logFile.absolutePath, 200,
                    )
                )
                val passed = (probe["passed"] as? JsonPrimitive)?.content == "true"
                if (passed || probe.containsKey("device")) {
                    setStatus("Driver dimuat. Render ke layar ${duration / 1000} detik…")
                    if (surfaceReady.await(5, TimeUnit.SECONDS) && cancelReason == null) {
                        val h = holder
                        if (h != null && h.surface.isValid) {
                            onscreen = parse(NativeVkTest.nativeRenderSurface(h.surface, duration))["onscreen"]
                        }
                    }
                }
            } catch (t: Throwable) {
                probe = JsonObject(mapOf("passed" to JsonPrimitive(false), "error" to JsonPrimitive("${t.javaClass.simpleName}: ${t.message}")))
            }
            runCatching { NativeVkTest.nativeShutdown() }
            val result = buildMap<String, JsonElement> {
                put("runId", JsonPrimitive(runId))
                put("label", JsonPrimitive("Pengujian sintetis — tidak mewakili performa Storm Connections"))
                put("synthetic", JsonPrimitive(true))
                put("timestamp", JsonPrimitive(started))
                put("durationMs", JsonPrimitive(System.currentTimeMillis() - started))
                put("driverId", JsonPrimitive(intent.getStringExtra(EXTRA_DRIVER_ID) ?: "system"))
                put("driverName", JsonPrimitive(intent.getStringExtra(EXTRA_DRIVER_NAME) ?: "Driver sistem"))
                put("mode", JsonPrimitive(mode))
                put("deviceModel", JsonPrimitive("${Build.MANUFACTURER} ${Build.MODEL} (${Build.DEVICE})"))
                put("androidSdk", JsonPrimitive(Build.VERSION.SDK_INT))
                cancelReason?.let { put("cancelReason", JsonPrimitive(it)) }
                putAll(probe)
                onscreen?.let { put("onscreen", it) }
                val off = (probe["offscreen"] as? JsonObject)?.get("passed")?.let { (it as? JsonPrimitive)?.content == "true" } ?: false
                val on = (onscreen as? JsonObject)?.get("passed")?.let { (it as? JsonPrimitive)?.content == "true" } ?: false
                put("passed", JsonPrimitive(off && on))
                put("offscreenPassed", JsonPrimitive(off))
                put("onscreenPassed", JsonPrimitive(on))
            }
            AtomicFiles.writeText(File(dir, "$runId.json"), AppJson.encodeToString(JsonObject.serializer(), JsonObject(result)))
            finishWith(runId)
        }, "nscm-vktest").apply { start() }
    }

    private fun parse(s: String): JsonObject = runCatching { AppJson.parseToJsonElement(s).jsonObject }
        .getOrElse { JsonObject(mapOf("error" to JsonPrimitive("JSON native tidak valid"), "raw" to JsonPrimitive(s.take(500)))) }

    private fun finishWith(runId: String?) = runOnUiThread {
        setResult(if (runId != null) RESULT_OK else RESULT_CANCELED, intent.putExtra(EXTRA_RUN_ID, runId))
        finish()
    }

    override fun surfaceCreated(h: SurfaceHolder) {
        holder = h
        surfaceReady.countDown()
    }

    override fun surfaceChanged(h: SurfaceHolder, format: Int, width: Int, height: Int) {}

    override fun surfaceDestroyed(h: SurfaceHolder) {
        // Render loop harus berhenti sebelum surface dilepas.
        if (cancelReason == null) cancelReason = "Surface dilepas (aplikasi ke background atau layar berubah)"
        NativeVkTest.nativeCancel()
        holder = null
        worker?.join(3000)
    }

    override fun onPause() {
        super.onPause()
        if (!isFinishing) {
            cancelReason = cancelReason ?: "Dibatalkan: aplikasi masuk background"
            NativeVkTest.nativeCancel()
        }
    }

    override fun onDestroy() {
        super.onDestroy()
        // Driver tidak dilepas secara aman; akhiri proses uji agar uji berikutnya bersih.
        if (isFinishing) Handler(Looper.getMainLooper()).postDelayed({ Process.killProcess(Process.myPid()) }, 400)
    }

    companion object {
        const val EXTRA_RUN_ID = "runId"
        const val EXTRA_OUT_DIR = "outDir"
        const val EXTRA_MODE = "mode"
        const val EXTRA_DRIVER_ID = "driverId"
        const val EXTRA_DRIVER_NAME = "driverName"
        const val EXTRA_DRIVER_DIR = "driverDir"
        const val EXTRA_LIB = "lib"
        const val EXTRA_DURATION_MS = "durationMs"
    }
}
