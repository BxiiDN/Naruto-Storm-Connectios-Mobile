package com.narutostorm.cm.ui.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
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
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.unit.dp
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.game.FileCategory
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.ui.components.Banner
import com.narutostorm.cm.ui.components.BannerKind
import com.narutostorm.cm.ui.components.ChoiceChips
import com.narutostorm.cm.ui.components.GhostButton
import com.narutostorm.cm.ui.components.KeyValue
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.ScreenHeader
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.theme.MonoStyle
import com.narutostorm.cm.ui.theme.Nscm

@Composable
fun InventoryScreen(c: AppContainer, onBack: () -> Unit) {
    val r by c.scan.lastResult.collectAsState()
    var filter by remember { mutableStateOf("") }
    var cat by remember { mutableStateOf<FileCategory?>(null) }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Inventaris file", r?.rootLabel ?: "Belum ada hasil scan") {
            GhostButton("Kembali", onBack, icon = Icons.AutoMirrored.Rounded.ArrowBack)
        }
        Spacer(Modifier.height(12.dp))
        val res = r ?: return@Column Banner("Belum ada hasil scan.", BannerKind.INFO)
        Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(16.dp)) {
            Column(Modifier.weight(0.9f).fillMaxHeight().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(12.dp)) {
                Banner("Inventaris hanya membaca file. Keberadaan EXE bukan bukti kompatibilitas; verifikasi menunggu runtime.", BannerKind.PENDING)
                NeonCard {
                    SectionLabel("Ringkasan")
                    KeyValue("Status", res.status.label)
                    KeyValue("File / folder", "${res.totalFiles} / ${res.totalDirs}")
                    KeyValue("Ukuran total", Format.bytes(res.totalBytes))
                    KeyValue("Durasi scan", Format.duration(res.durationMs))
                    KeyValue("Versi terdeteksi", res.detectedVersion ?: "Tidak terdeteksi")
                    res.versionSource?.let { KeyValue("Sumber versi", it) }
                    res.productName?.let { KeyValue("ProductName", it) }
                    res.steamAppId?.let { KeyValue("steam_appid.txt", it) }
                    res.mainExeCandidate?.let { KeyValue("Kandidat EXE utama", it) }
                }
                NeonCard {
                    SectionLabel("Kategori")
                    val max = res.categories.values.maxOfOrNull { it.bytes }?.coerceAtLeast(1) ?: 1
                    res.categories.entries.sortedByDescending { it.value.bytes }.forEach { (k, v) ->
                        Column(Modifier.padding(vertical = 4.dp)) {
                            Row { Text(k.label, Modifier.weight(1f), color = Nscm.Text); Text("${v.count} · ${Format.bytes(v.bytes)}", color = Nscm.TextDim) }
                            Box(Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp)).background(Nscm.Outline)) {
                                Box(Modifier.fillMaxWidth(v.bytes.toFloat() / max).height(6.dp).background(Nscm.Cyan))
                            }
                        }
                    }
                }
                NeonCard(accent = Nscm.Orange) {
                    SectionLabel("Executable (header PE)")
                    if (res.executables.isEmpty()) Text("Tidak ada file .exe.", color = Nscm.TextDim)
                    res.executables.forEach { e ->
                        Column(Modifier.padding(vertical = 6.dp)) {
                            Text(e.path, color = Nscm.Text, style = MaterialTheme.typography.titleSmall)
                            val pe = e.pe
                            Text(
                                if (pe != null) "${pe.machine} · ${pe.subsystem}${if (pe.isDll) " · DLL" else ""} · ${Format.bytes(e.size)}" +
                                    (pe.bestVersion?.let { " · versi $it" } ?: "")
                                else "Tidak terbaca: ${e.error}",
                                color = if (pe != null) Nscm.TextDim else Nscm.Error, style = MaterialTheme.typography.bodySmall,
                            )
                        }
                    }
                }
                if (res.warnings.isNotEmpty()) NeonCard(accent = Nscm.Warning) {
                    SectionLabel("Peringatan")
                    res.warnings.forEach { Text("• $it", color = Nscm.Warning, style = MaterialTheme.typography.bodySmall) }
                }
            }
            NeonCard(Modifier.weight(1.1f).fillMaxHeight()) {
                SectionLabel("Daftar file (${res.files.size}${if (res.truncated) "+, dipotong" else ""})")
                Spacer(Modifier.height(8.dp))
                OutlinedTextField(filter, { filter = it }, singleLine = true, placeholder = { Text("Cari path…") }, modifier = Modifier.fillMaxWidth())
                Spacer(Modifier.height(8.dp))
                ChoiceChips(listOf<FileCategory?>(null) + res.categories.keys.sortedBy { it.ordinal }, cat, { it?.label?.substringBefore(" (") ?: "Semua" }) { cat = it }
                Spacer(Modifier.height(8.dp))
                val shown = remember(res, filter, cat) {
                    res.files.asSequence().filter { (cat == null || it.category == cat) && (filter.isBlank() || it.path.contains(filter, true)) }.take(3000).toList()
                }
                LazyColumn(Modifier.fillMaxSize()) {
                    items(shown, key = { it.path }) { f ->
                        Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
                            Text(f.path, Modifier.weight(1f), style = MonoStyle, color = Nscm.Text, maxLines = 1)
                            Text(Format.bytes(f.size), Modifier.width(90.dp), style = MonoStyle, color = Nscm.TextDim)
                        }
                    }
                }
            }
        }
    }
}
