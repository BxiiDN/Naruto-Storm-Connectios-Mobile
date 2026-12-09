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
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Archive
import androidx.compose.material.icons.rounded.Backup
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.FileDownload
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.Restore
import androidx.compose.material3.IconButton
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.RadioButton
import androidx.compose.material3.RadioButtonDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.core.CreateDocumentInDownloads
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.safeName
import com.narutostorm.cm.saves.BackupInfo
import com.narutostorm.cm.saves.SaveFileInfo
import com.narutostorm.cm.saves.SaveFormatStatus
import com.narutostorm.cm.ui.components.Banner
import com.narutostorm.cm.ui.components.BannerKind
import com.narutostorm.cm.ui.components.ChakraButton
import com.narutostorm.cm.ui.components.ConfirmDialog
import com.narutostorm.cm.ui.components.GhostButton
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.ScreenHeader
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.components.StatusChip
import com.narutostorm.cm.ui.components.TextInputDialog
import com.narutostorm.cm.ui.theme.MonoStyle
import com.narutostorm.cm.ui.theme.Nscm
import kotlinx.coroutines.launch

@Composable
fun SavesScreen(c: AppContainer) {
    val cfg by c.saves.config.collectAsState()
    val rev by c.saves.revision.collectAsState()
    val scope = rememberCoroutineScope()
    var viewId by remember { mutableStateOf(cfg.activeId) }
    val viewProfile = cfg.profiles.firstOrNull { it.id == viewId } ?: cfg.profiles.first()
    var files by remember { mutableStateOf<List<SaveFileInfo>>(emptyList()) }
    var backups by remember { mutableStateOf<List<BackupInfo>>(emptyList()) }
    var busy by remember { mutableStateOf(false) }
    var dialog by remember { mutableStateOf<String?>(null) }
    var confirmRestore by remember { mutableStateOf<BackupInfo?>(null) }
    var confirmDeleteBackup by remember { mutableStateOf<BackupInfo?>(null) }
    var confirmDeleteFile by remember { mutableStateOf<SaveFileInfo?>(null) }
    var exportBackup by remember { mutableStateOf<BackupInfo?>(null) }

    LaunchedEffect(viewProfile.id, rev) {
        files = runCatching { c.saves.listFiles(viewProfile.id) }.getOrDefault(emptyList())
        backups = runCatching { c.saves.listBackups(viewProfile.id) }.getOrDefault(emptyList())
    }
    fun run(block: suspend () -> String) {
        busy = true
        scope.launch {
            c.messages.post(runCatching { block() }.getOrElse { StorageErrors.friendly(it) })
            busy = false
        }
    }
    val importFiles = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { uris: List<Uri> ->
        if (uris.isNotEmpty()) run { c.saves.importFiles(viewProfile.id, uris) }
    }
    val importZip = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) run { c.saves.importZip(viewProfile.id, uri) }
    }
    val export = rememberLauncherForActivityResult(CreateDocumentInDownloads("application/zip")) { uri: Uri? ->
        if (uri != null) run { c.saves.exportProfile(viewProfile.id, uri) }
    }
    val exportB = rememberLauncherForActivityResult(CreateDocumentInDownloads("application/zip")) { uri: Uri? ->
        val b = exportBackup
        if (uri != null && b != null) run { c.saves.exportBackup(b.file, uri) }
    }

    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Save", "Direktori save milik launcher, disiapkan untuk runtime")
        Spacer(Modifier.height(10.dp))
        Banner("Format save PC belum diverifikasi dan tidak dikonversi. File disimpan apa adanya; setiap penggantian/restore didahului backup otomatis.", BannerKind.PENDING)
        Spacer(Modifier.height(12.dp))
        Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            NeonCard(Modifier.width(300.dp).fillMaxHeight()) {
                SectionLabel("Profil save")
                Spacer(Modifier.height(6.dp))
                Column(Modifier.weight(1f).verticalScroll(rememberScrollState())) {
                    cfg.profiles.forEach { p ->
                        Row(Modifier.fillMaxWidth().clickable { viewId = p.id }.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                            RadioButton(p.id == cfg.activeId, { scope.launch { c.saves.setActive(p.id); viewId = p.id } },
                                colors = RadioButtonDefaults.colors(selectedColor = Nscm.Orange))
                            Column(Modifier.weight(1f)) {
                                Text(p.name, color = if (p.id == viewProfile.id) Nscm.Cyan else Nscm.Text, style = MaterialTheme.typography.titleMedium)
                                Text(if (p.id == cfg.activeId) "Aktif untuk runtime" else "Dibuat ${Format.dateTime(p.createdAt)}", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                            }
                        }
                    }
                }
                GhostButton("Profil baru", { dialog = "new" }, Modifier.fillMaxWidth(), icon = Icons.Rounded.Add)
                Spacer(Modifier.height(6.dp))
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    GhostButton("Ubah", { dialog = "rename" }, Modifier.weight(1f), icon = Icons.Rounded.Edit)
                    GhostButton("Hapus", { dialog = "delete" }, Modifier.weight(1f), icon = Icons.Rounded.Delete, enabled = cfg.profiles.size > 1, color = Nscm.Error)
                }
            }
            Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                NeonCard {
                    SectionLabel("File · ${viewProfile.name}")
                    Text(c.saves.profileDir(viewProfile.id).absolutePath, style = MonoStyle, color = Nscm.TextDim)
                    Spacer(Modifier.height(10.dp))
                    Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        ChakraButton("Impor file", { importFiles.launch(arrayOf("*/*")) }, icon = Icons.Rounded.FileUpload, enabled = !busy, height = 48.dp)
                        GhostButton("Impor ZIP", { importZip.launch(arrayOf("application/zip", "application/octet-stream", "*/*")) }, icon = Icons.Rounded.Archive, enabled = !busy)
                        GhostButton("Ekspor ZIP", { export.launch("save-${safeName(viewProfile.name)}-${Format.stamp()}.zip") }, icon = Icons.Rounded.FileDownload, enabled = !busy && files.isNotEmpty())
                        GhostButton("Buat backup", { run { "Backup dibuat: " + c.saves.createBackup(viewProfile.id).name } }, icon = Icons.Rounded.Backup, enabled = !busy, color = Nscm.OrangeLight)
                    }
                    Spacer(Modifier.height(10.dp))
                    if (files.isEmpty()) Text("Belum ada file save di profil ini.", color = Nscm.TextDim)
                    files.forEach { f ->
                        Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                            Column(Modifier.weight(1f)) {
                                Text(f.path, color = Nscm.Text)
                                Text("${Format.bytes(f.size)} · ${Format.dateTime(f.modified)} · sha256 ${f.sha256}…", style = MonoStyle, color = Nscm.TextDim)
                            }
                            StatusChip(f.status.label, if (f.status == SaveFormatStatus.UNVERIFIED) Nscm.Warning else Nscm.TextDim)
                            IconButton(onClick = { confirmDeleteFile = f }) { Icon(Icons.Rounded.Delete, "Hapus", tint = Nscm.Error) }
                        }
                    }
                }
                NeonCard(Modifier.fillMaxWidth(), accent = Nscm.OrangeLight) {
                    SectionLabel("Backup (${backups.size})")
                    Spacer(Modifier.height(6.dp))
                    if (backups.isEmpty()) Text("Belum ada backup.", color = Nscm.TextDim)
                    backups.forEach { b ->
                        Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                            Column(Modifier.weight(1f)) {
                                Text(Format.dateTime(b.created) + " · " + b.reason.replace('-', ' '), color = Nscm.Text)
                                Text("${b.file.name} · ${Format.bytes(b.size)}", style = MonoStyle, color = Nscm.TextDim)
                            }
                            GhostButton("Restore", { confirmRestore = b }, icon = Icons.Rounded.Restore, enabled = !busy, color = Nscm.OrangeLight)
                            IconButton(onClick = { exportBackup = b; exportB.launch(b.file.name) }) { Icon(Icons.Rounded.FileDownload, "Ekspor", tint = Nscm.Cyan) }
                            IconButton(onClick = { confirmDeleteBackup = b }) { Icon(Icons.Rounded.Delete, "Hapus", tint = Nscm.Error) }
                        }
                    }
                }
            }
        }
    }
    when (dialog) {
        "new" -> TextInputDialog("Profil save baru", "Profil ${cfg.profiles.size + 1}", "Buat", { n -> run { c.saves.createProfile(n).let { viewId = it.id; "Profil \"${it.name}\" dibuat dan diaktifkan." } } }) { dialog = null }
        "rename" -> TextInputDialog("Ganti nama profil", viewProfile.name, onConfirm = { n -> run { c.saves.renameProfile(viewProfile.id, n); "Nama profil diubah." } }) { dialog = null }
        "delete" -> ConfirmDialog("Hapus profil \"${viewProfile.name}\"?", "Isi profil dicadangkan ke backup sebelum dihapus.", "Hapus", danger = true,
            onConfirm = { run { c.saves.deleteProfile(viewProfile.id).also { viewId = c.saves.config.value.activeId } } }) { dialog = null }
    }
    confirmRestore?.let { b ->
        ConfirmDialog("Restore backup?", "Isi profil sekarang akan diganti dengan ${b.file.name}. Kondisi sekarang dicadangkan dulu.", "Restore",
            onConfirm = { run { c.saves.restore(b) } }) { confirmRestore = null }
    }
    confirmDeleteBackup?.let { b ->
        ConfirmDialog("Hapus backup?", b.file.name, "Hapus", danger = true, onConfirm = { run { c.saves.deleteBackup(b); "Backup dihapus." } }) { confirmDeleteBackup = null }
    }
    confirmDeleteFile?.let { f ->
        ConfirmDialog("Hapus file save?", "${f.path} akan dihapus dari profil (backup dibuat lebih dulu).", "Hapus", danger = true,
            onConfirm = { run { c.saves.deleteFile(viewProfile.id, f.path) } }) { confirmDeleteFile = null }
    }
}
