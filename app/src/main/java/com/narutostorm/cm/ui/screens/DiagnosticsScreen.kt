package com.narutostorm.cm.ui.screens

import android.content.ClipData
import android.content.ClipboardManager
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.FileDownload
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.gamepad.InputTestSummary
import com.narutostorm.cm.runtime.RuntimeRegistry
import com.narutostorm.cm.ui.components.ChakraButton
import com.narutostorm.cm.ui.components.GhostButton
import com.narutostorm.cm.ui.components.KeyValue
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.ScreenHeader
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.theme.Nscm
import kotlinx.coroutines.launch
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive

@Composable
fun DiagnosticsScreen(c: AppContainer) {
    val ctx = LocalContext.current
    val scope = rememberCoroutineScope()
    val folder by c.folder.state.collectAsState()
    val scan by c.scan.lastResult.collectAsState()
    val runtime by c.runtimeStatus.collectAsState()
    val pads by c.gamepads.devices.collectAsState()
    val tests by c.driverTests.results.collectAsState()
    val app = remember { c.diagnostics.appInfo() }
    val device = remember { c.diagnostics.deviceInfo() }
    val input = remember { c.gamepads.sessionLog.summary() }

    val status = linkedMapOf(
        "Folder game" to (folder.config.label?.let { "$it — ${folder.access.label}" } ?: folder.access.label),
        "Scan terakhir" to (scan?.let { "${Format.dateTime(it.startedAt)}: ${it.totalFiles} file, ${Format.bytes(it.totalBytes)}, ${it.status.label}" } ?: "Belum ada"),
        "Versi terdeteksi" to (scan?.detectedVersion ?: "Tidak terdeteksi"),
        "Runtime" to when (val r = runtime) {
            RuntimeRegistry.Status.NotInstalled -> "Belum terpasang (kontrak antarmuka v${RuntimeRegistry.SUPPORTED_ABI} siap)"
            is RuntimeRegistry.Status.Ready -> "${r.runtime.info.name} ${r.runtime.info.version}"
            is RuntimeRegistry.Status.Incompatible -> r.reason
            is RuntimeRegistry.Status.Broken -> r.reason
        },
        "Gamepad" to (pads.joinToString { "${it.name} (${it.connection.label.substringBefore(" (")}${if (it.connected) "" else ", terputus"})" }.ifEmpty { "Tidak ada" }),
        "Uji driver terakhir" to (tests.firstOrNull()?.let { "${it.driverName}: ${if (it.passed) "lulus" else "gagal"} (${Format.dateTime(it.timestamp)}, sintetis)" } ?: "Belum ada"),
        "Tes input sesi ini" to "maks ${input.touchMaxPointers} sentuhan, ${input.touchCombos.size} kombinasi, ${input.gamepadKeys.values.sumOf { it.size }} tombol gamepad",
    )

    fun report(): JsonObject {
        fun obj(m: Map<String, String>) = JsonObject(m.mapValues { JsonPrimitive(it.value) })
        c.diagnostics.saveInputSummary(c.gamepads.sessionLog.summary())
        return c.diagnostics.buildReport(mapOf<String, JsonElement>(
            "status" to obj(status),
            "scanSummary" to (scan?.let { AppJson.encodeToJsonElement(com.narutostorm.cm.game.ScanResult.serializer(), it.summary()) } ?: JsonPrimitive("none")),
            "inputTest" to AppJson.encodeToJsonElement(InputTestSummary.serializer(), c.gamepads.sessionLog.summary()),
            "launchConfigPreview" to AppJson.encodeToJsonElement(com.narutostorm.cm.runtime.LaunchConfig.serializer(), c.launcher.buildConfig()),
        ))
    }
    val exporter = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/zip")) { uri: Uri? ->
        if (uri != null) scope.launch {
            c.messages.post(runCatching { c.diagnostics.export(uri, report()) }.getOrElse { "Ekspor gagal: ${StorageErrors.friendly(it)}" })
        }
    }

    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Diagnostik", "Semua data lokal & offline — tidak ada yang dikirim ke internet") {
            GhostButton("Salin ringkasan", {
                val text = (app + device + status).entries.joinToString("\n") { "${it.key}: ${it.value}" }
                ctx.getSystemService(ClipboardManager::class.java).setPrimaryClip(ClipData.newPlainText("NarutoStorm CM", text))
                c.messages.post("Ringkasan disalin.")
            }, icon = Icons.Rounded.ContentCopy)
            ChakraButton("Ekspor diagnostik (.zip)", { exporter.launch("nscm-diagnostik-${Format.stamp()}.zip") }, icon = Icons.Rounded.FileDownload, height = 48.dp)
        }
        Spacer(Modifier.height(12.dp))
        Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                NeonCard { SectionLabel("Aplikasi"); app.forEach { KeyValue(it.key, it.value) } }
                NeonCard { SectionLabel("Perangkat"); device.forEach { KeyValue(it.key, it.value) } }
            }
            Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                NeonCard(accent = Nscm.Orange) { SectionLabel("Status launcher"); status.forEach { KeyValue(it.key, it.value) } }
                RuntimeReadinessCard(scan)
                NeonCard {
                    SectionLabel("Isi ekspor")
                    Text(
                        "report.json (aplikasi, perangkat, status, ringkasan scan, tes input, pratinjau konfigurasi peluncuran), scan_inventory.json, " +
                            "driver_tests/*, input_tests/*, config/*.json, runtime/launch_config.json, logs/app_log*.txt",
                        color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall,
                    )
                }
            }
        }
    }
}

@Composable
private fun RuntimeReadinessCard(scan: com.narutostorm.cm.game.ScanResult?) {
    NeonCard(accent = Nscm.Cyan) {
        SectionLabel("Runtime native (static recompilation)")
        Text(
            "Runtime game belum terpasang. Kode game x86-64 diterjemahkan ke ARM64 di PC dengan nscm-recomp; " +
                "hasilnya bersifat pribadi dan tidak diunggah ke mana pun. Analisis di bawah hanya petunjuk, bukan klaim kompatibilitas.",
            color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall,
        )
        Spacer(Modifier.height(8.dp))
        val r = scan?.readiness
        when {
            scan == null -> Text("Scan folder game untuk menganalisis EXE utama.", color = Nscm.TextDim)
            r == null -> Text("Analisis EXE belum tersedia${scan.readinessError?.let { ": $it" } ?: " (EXE utama tidak terdeteksi)."}", color = Nscm.Warning)
            else -> {
                KeyValue("EXE dianalisis", r.path)
                KeyValue("Arsitektur", if (r.is64Bit) "x86-64 (didukung rekompiler)" else "bukan 64-bit (belum didukung)")
                KeyValue("Fungsi di .pdata", "%,d".format(r.pdataFunctions))
                KeyValue("Import Win32", "${r.importCount} dari ${r.importsByDll.size} DLL · ${r.implementedImports} sudah diimplementasikan runtime")
                KeyValue("Relokasi / TLS callback", "${if (r.hasRelocations) "ada" else "tidak ada"} / ${r.tlsCallbacks}")
                Spacer(Modifier.height(6.dp))
                Text("Subsistem yang dibutuhkan", color = Nscm.Text, style = MaterialTheme.typography.titleSmall)
                r.subsystems.forEach { n ->
                    Text(
                        "• ${n.area}: ${n.importCount} fungsi" + (if (n.implemented > 0) " (${n.implemented} siap)" else " (belum ada)") + " — ${n.dlls.joinToString(limit = 6)}",
                        color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall,
                    )
                }
                if (r.protectionHints.isNotEmpty()) {
                    Spacer(Modifier.height(6.dp))
                    Text("Indikasi perlindungan (perlu verifikasi)", color = Nscm.Warning, style = MaterialTheme.typography.titleSmall)
                    r.protectionHints.forEach { Text("• $it", color = Nscm.Warning, style = MaterialTheme.typography.bodySmall) }
                }
            }
        }
    }
}
