package com.narutostorm.cm.ui.screens

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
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
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.ArrowDownward
import androidx.compose.material.icons.rounded.ArrowUpward
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.mods.ModEntry
import com.narutostorm.cm.ui.components.Banner
import com.narutostorm.cm.ui.components.BannerKind
import com.narutostorm.cm.ui.components.ChakraButton
import com.narutostorm.cm.ui.components.ConfirmDialog
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.ScreenHeader
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.components.StatusChip
import com.narutostorm.cm.ui.theme.MonoStyle
import com.narutostorm.cm.ui.theme.Nscm
import kotlinx.coroutines.launch

@Composable
fun ModsScreen(c: AppContainer) {
    val st by c.mods.state.collectAsState()
    val progress by c.mods.importProgress.collectAsState()
    val scope = rememberCoroutineScope()
    var confirmDelete by remember { mutableStateOf<ModEntry?>(null) }
    var expanded by remember { mutableStateOf<String?>(null) }
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) scope.launch { c.messages.post(runCatching { c.mods.import(uri) }.getOrElse { "Impor mod gagal: ${StorageErrors.friendly(it)}" }) }
    }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Mods", "${st.mods.size} mod · ${st.mods.count { it.enabled }} aktif · disimpan terpisah dari data game") {
            ChakraButton("Impor arsip mod (.zip)", { picker.launch(arrayOf("application/zip", "application/octet-stream", "*/*")) }, icon = Icons.Rounded.FileUpload, enabled = progress == null, height = 48.dp)
        }
        Spacer(Modifier.height(10.dp))
        Banner("Aktivasi hanya menyimpan konfigurasi dan urutan pemuatan. Penerapan ke game menunggu runtime. DLL/EXE di dalam paket mod tidak pernah dijalankan.", BannerKind.PENDING)
        progress?.let {
            Spacer(Modifier.height(8.dp))
            Text(it, color = Nscm.Cyan)
            LinearProgressIndicator(Modifier.fillMaxWidth(), color = Nscm.Cyan, trackColor = Nscm.Outline)
        }
        Spacer(Modifier.height(12.dp))
        Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            LazyColumn(Modifier.weight(1f).fillMaxHeight(), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                if (st.mods.isEmpty()) item { Text("Belum ada mod. Impor arsip ZIP; metadata dibaca dari mod.json bila ada.", color = Nscm.TextDim) }
                itemsIndexed(st.mods, key = { _, m -> m.meta.id }) { i, m ->
                    val conflicts = st.conflicts.count { m.meta.id in it.modIds }
                    NeonCard(Modifier.fillMaxWidth(), accent = if (m.enabled) Nscm.Orange else Nscm.Outline, padding = 14.dp) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text("#${i + 1}", Modifier.width(40.dp), color = Nscm.TextDim, style = MaterialTheme.typography.titleMedium)
                            Column(Modifier.weight(1f)) {
                                Text(m.meta.name + (m.meta.version?.let { " v$it" } ?: ""), color = Nscm.Text, style = MaterialTheme.typography.titleMedium)
                                Text(listOfNotNull(m.meta.author?.let { "oleh $it" }, "${m.meta.fileCount} file", Format.bytes(m.meta.totalBytes)).joinToString(" · "), color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                            }
                            if (m.meta.blockedExecutables.isNotEmpty()) StatusChip("${m.meta.blockedExecutables.size} exe/dll diblokir", Nscm.Warning)
                            if (m.enabled && conflicts > 0) { Spacer(Modifier.width(6.dp)); StatusChip("$conflicts konflik", Nscm.Error) }
                            IconButton(onClick = { scope.launch { c.mods.move(m.meta.id, -1) } }, enabled = i > 0) { Icon(Icons.Rounded.ArrowUpward, "Naik", tint = if (i > 0) Nscm.Cyan else Nscm.Outline) }
                            IconButton(onClick = { scope.launch { c.mods.move(m.meta.id, 1) } }, enabled = i < st.mods.lastIndex) { Icon(Icons.Rounded.ArrowDownward, "Turun", tint = if (i < st.mods.lastIndex) Nscm.Cyan else Nscm.Outline) }
                            Switch(m.enabled, { v -> scope.launch { c.mods.setEnabled(m.meta.id, v) } }, colors = SwitchDefaults.colors(checkedTrackColor = Nscm.Orange, checkedThumbColor = Color.White))
                            IconButton(onClick = { expanded = if (expanded == m.meta.id) null else m.meta.id }) {
                                Icon(if (expanded == m.meta.id) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore, "Detail", tint = Nscm.TextDim)
                            }
                        }
                        if (expanded == m.meta.id) {
                            Spacer(Modifier.height(8.dp))
                            m.meta.description?.let { Text(it, color = Nscm.Text, style = MaterialTheme.typography.bodyMedium) }
                            Text("Sumber: ${m.meta.sourceFile} · metadata: ${m.meta.metadataSource}" + (m.meta.strippedRoot?.let { " · akar: $it" } ?: ""), color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                            Text("Diimpor ${Format.dateTime(m.meta.importedAt)}", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                            if (m.meta.blockedExecutables.isNotEmpty()) {
                                Spacer(Modifier.height(6.dp))
                                Text("Tidak akan dijalankan: ${m.meta.blockedExecutables.take(10).joinToString()}", color = Nscm.Warning, style = MaterialTheme.typography.bodySmall)
                            }
                            Spacer(Modifier.height(6.dp))
                            m.meta.files.take(200).forEach { f -> Text("${f.path}  (${Format.bytes(f.size)})", style = MonoStyle, color = Nscm.TextDim) }
                            if (m.meta.files.size > 200) Text("… ${m.meta.files.size - 200} file lagi", color = Nscm.TextDim)
                            Spacer(Modifier.height(8.dp))
                            com.narutostorm.cm.ui.components.GhostButton("Hapus mod", { confirmDelete = m }, icon = Icons.Rounded.Delete, color = Nscm.Error)
                        }
                    }
                }
            }
            NeonCard(Modifier.width(340.dp).fillMaxHeight(), accent = if (st.conflicts.isEmpty()) Nscm.Success else Nscm.Error) {
                SectionLabel("Konflik path (${st.conflicts.size})")
                Spacer(Modifier.height(6.dp))
                Text("Hanya mod aktif yang diperiksa. Mod lebih bawah dalam urutan menimpa mod di atasnya.", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(8.dp))
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    if (st.conflicts.isEmpty()) Text("Tidak ada konflik.", color = Nscm.Success)
                    val names = st.mods.associate { it.meta.id to it.meta.name }
                    st.conflicts.take(300).forEach { k ->
                        Column(Modifier.padding(vertical = 4.dp)) {
                            Text(k.path, style = MonoStyle, color = Nscm.Text)
                            Text(k.modIds.joinToString(" → ") { names[it] ?: it } + "  ⇒ menang: ${names[k.winnerId] ?: k.winnerId}", color = Nscm.OrangeLight, style = MaterialTheme.typography.bodySmall)
                        }
                    }
                }
            }
        }
    }
    confirmDelete?.let { m ->
        ConfirmDialog("Hapus mod \"${m.meta.name}\"?", "File mod di penyimpanan launcher dihapus. Data game tidak tersentuh.", "Hapus", danger = true,
            onConfirm = { scope.launch { c.mods.delete(m.meta.id) } }) { confirmDelete = null }
    }
}
