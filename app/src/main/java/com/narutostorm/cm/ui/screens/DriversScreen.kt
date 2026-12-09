package com.narutostorm.cm.ui.screens

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.DeleteSweep
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.Science
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.RadioButtonDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.driver.DriverRepository
import com.narutostorm.cm.driver.ImportOutcome
import com.narutostorm.cm.driver.InstalledDriver
import com.narutostorm.cm.driver.IssueLevel
import com.narutostorm.cm.driver.ValidationIssue
import com.narutostorm.cm.driver.test.DriverTestSummary
import com.narutostorm.cm.ui.components.Banner
import com.narutostorm.cm.ui.components.BannerKind
import com.narutostorm.cm.ui.components.ChakraButton
import com.narutostorm.cm.ui.components.ConfirmDialog
import com.narutostorm.cm.ui.components.GhostButton
import com.narutostorm.cm.ui.components.KeyValue
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.ScreenHeader
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.components.StatusChip
import com.narutostorm.cm.ui.theme.Nscm
import kotlinx.coroutines.launch

@Composable
fun DriversScreen(c: AppContainer) {
    val st by c.drivers.state.collectAsState()
    val results by c.driverTests.results.collectAsState()
    val scope = rememberCoroutineScope()
    var outcome by remember { mutableStateOf<ImportOutcome?>(null) }
    var importing by remember { mutableStateOf(false) }
    var confirmDelete by remember { mutableStateOf<InstalledDriver?>(null) }
    var pendingRun by rememberSaveable { mutableStateOf<String?>(null) }
    var pendingName by rememberSaveable { mutableStateOf("") }

    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) {
            importing = true
            scope.launch {
                runCatching { c.drivers.import(uri) }.onSuccess { outcome = it }.onFailure { c.messages.post("Impor driver gagal: ${StorageErrors.friendly(it)}") }
                importing = false
            }
        }
    }
    val testLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        val run = pendingRun
        if (run != null) scope.launch { c.driverTests.onRunFinished(run, pendingName); pendingRun = null }
    }
    fun startTest(d: InstalledDriver?) {
        val (run, intent) = c.driverTests.newRunIntent(d)
        pendingRun = run
        pendingName = d?.let { "${it.meta.name} ${it.meta.driverVersion}" } ?: DriverRepository.SYSTEM_NAME
        testLauncher.launch(intent)
    }

    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Driver", "Vulkan bawaan atau paket Turnip (adrenotools) · uji di proses terpisah tanpa root") {
            ChakraButton(if (importing) "Memeriksa paket…" else "Impor paket Turnip (.zip)", { picker.launch(arrayOf("application/zip", "application/octet-stream", "*/*")) },
                icon = Icons.Rounded.FileUpload, enabled = !importing, height = 48.dp)
        }
        Spacer(Modifier.height(10.dp))
        Banner("Hasil uji adalah pengujian sintetis (scene sederhana), bukan performa Storm Connections. Belum ada rekomendasi driver terbaik sebelum game diuji.", BannerKind.PENDING)
        Spacer(Modifier.height(12.dp))
        Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                SectionLabel("Driver terpasang")
                DriverItem(DriverRepository.SYSTEM_NAME, "Driver Vulkan Qualcomm dari sistem (dimuat lewat libvulkan.so)", st.activeId == DriverRepository.SYSTEM_ID,
                    onSelect = { scope.launch { c.drivers.setActive(DriverRepository.SYSTEM_ID) } }, onTest = { startTest(null) })
                st.installed.forEach { d ->
                    DriverItem(
                        "${d.meta.name} ${d.meta.driverVersion}",
                        "${d.meta.vendor} · paket ${d.meta.packageVersion} · ${d.meta.author} · ${d.meta.libraryName} · min API ${d.meta.minApi} · ${Format.bytes(d.sizeBytes)}",
                        st.activeId == d.id,
                        onSelect = { scope.launch { c.drivers.setActive(d.id) } }, onTest = { startTest(d) }, onDelete = { confirmDelete = d },
                        issues = d.validation.issues.filter { it.level != IssueLevel.INFO },
                    )
                }
            }
            Column(Modifier.weight(1.1f).fillMaxHeight().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    SectionLabel("Hasil uji sintetis (${results.size})", Modifier.weight(1f))
                    if (results.isNotEmpty()) GhostButton("Hapus semua", { scope.launch { c.driverTests.clear() } }, icon = Icons.Rounded.DeleteSweep, color = Nscm.Error)
                }
                if (results.isEmpty()) Text("Belum ada hasil. Tekan \"Uji\" pada driver.", color = Nscm.TextDim)
                results.forEach { TestResultCard(it) }
            }
        }
    }

    outcome?.let { o ->
        AlertDialog(
            onDismissRequest = { outcome = null },
            title = { Text(if (o.installed != null) "Driver dipasang" else "Paket ditolak") },
            text = {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    Text(o.sourceName, color = Nscm.TextDim)
                    o.validation.meta?.let { Text("${it.name} ${it.driverVersion} (${it.vendor})", color = Nscm.Text) }
                    Spacer(Modifier.height(8.dp))
                    o.validation.issues.forEach { IssueLine(it) }
                    Spacer(Modifier.height(8.dp))
                    o.validation.libraries.forEach { l ->
                        Text("${l.name}: ${l.elf?.let { "${it.machineName}, ${if (it.isSharedObject) "shared" else "bukan shared"}, needs ${it.needed.size}" } ?: l.error}", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                    }
                }
            },
            confirmButton = { TextButton(onClick = { outcome = null }) { Text("Tutup", color = Nscm.Orange) } },
            containerColor = Nscm.Surface2,
        )
    }
    confirmDelete?.let { d ->
        ConfirmDialog("Hapus driver?", "${d.meta.name} ${d.meta.driverVersion} dihapus dari penyimpanan launcher.", "Hapus", danger = true,
            onConfirm = { scope.launch { c.drivers.delete(d.id) } }) { confirmDelete = null }
    }
}

@Composable
private fun IssueLine(i: ValidationIssue) {
    val col = when (i.level) { IssueLevel.ERROR -> Nscm.Error; IssueLevel.WARNING -> Nscm.Warning; IssueLevel.INFO -> Nscm.TextDim }
    Text("${when (i.level) { IssueLevel.ERROR -> "✖"; IssueLevel.WARNING -> "⚠"; IssueLevel.INFO -> "ℹ" }} ${i.message}", color = col, style = MaterialTheme.typography.bodySmall)
}

@Composable
private fun DriverItem(name: String, desc: String, active: Boolean, onSelect: () -> Unit, onTest: () -> Unit, onDelete: (() -> Unit)? = null, issues: List<ValidationIssue> = emptyList()) {
    NeonCard(Modifier.fillMaxWidth().clickable(onClick = onSelect), accent = if (active) Nscm.Orange else Nscm.Outline, padding = 14.dp) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            RadioButton(active, onSelect, colors = RadioButtonDefaults.colors(selectedColor = Nscm.Orange))
            Column(Modifier.weight(1f)) {
                Text(name, color = Nscm.Text, style = MaterialTheme.typography.titleMedium)
                Text(desc, color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
            }
            GhostButton("Uji", onTest, icon = Icons.Rounded.Science)
            if (onDelete != null) { Spacer(Modifier.width(6.dp)); GhostButton("Hapus", onDelete, icon = Icons.Rounded.Delete, color = Nscm.Error) }
        }
        if (issues.isNotEmpty()) Column(Modifier.padding(start = 48.dp, top = 4.dp)) { issues.forEach { IssueLine(it) } }
    }
}

@Composable
private fun TestResultCard(r: DriverTestSummary) {
    NeonCard(Modifier.fillMaxWidth(), accent = if (r.passed) Nscm.Success else Nscm.Error, padding = 14.dp) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text(r.driverName, color = Nscm.Text, style = MaterialTheme.typography.titleMedium)
                Text("${Format.dateTime(r.timestamp)} · PENGUJIAN SINTETIS", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
            }
            StatusChip(if (r.passed) "Lulus" else if (r.offscreenPassed) "Sebagian" else "Gagal", if (r.passed) Nscm.Success else if (r.offscreenPassed) Nscm.Warning else Nscm.Error)
        }
        Spacer(Modifier.height(6.dp))
        r.deviceName?.let { KeyValue("GPU", it) }
        r.apiVersion?.let { KeyValue("Vulkan API", it) }
        r.driverVersion?.let { KeyValue("Versi driver", it) }
        r.driverInfo?.let { KeyValue("Info driver", it) }
        KeyValue("Render offscreen", if (r.offscreenPassed) "Piksel sesuai harapan" else "Tidak lulus")
        r.gpuMs?.let { KeyValue("Waktu GPU (1024 instans)", "%.3f ms".format(it)) }
        r.submitMs?.let { KeyValue("Submit→fence", "%.3f ms".format(it)) }
        r.avgFps?.let { KeyValue("Render ke layar", "%.1f fps rata-rata (vsync), p95 %.2f ms".format(it, r.frameP95 ?: 0.0)) }
        if (r.features.isNotEmpty()) KeyValue("Fitur", "BC: ${yn(r.features["textureCompressionBC"])}, geometry: ${yn(r.features["geometryShader"])}, tessellation: ${yn(r.features["tessellationShader"])}, ${r.extensionCount} ekstensi")
        r.cancelReason?.let { Text(it, color = Nscm.Warning, style = MaterialTheme.typography.bodySmall) }
        r.error?.let { Text("Error: $it", color = Nscm.Error, style = MaterialTheme.typography.bodySmall) }
    }
}

private fun yn(b: Boolean?) = when (b) { true -> "ya"; false -> "tidak"; null -> "?" }
