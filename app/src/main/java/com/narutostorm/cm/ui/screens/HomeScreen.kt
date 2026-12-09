package com.narutostorm.cm.ui.screens

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowForward
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.Inventory2
import androidx.compose.material.icons.rounded.PlayArrow
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.R
import com.narutostorm.cm.core.Format
import com.narutostorm.cm.driver.DriverRepository
import com.narutostorm.cm.game.FolderAccess
import com.narutostorm.cm.game.GameFileStatus
import com.narutostorm.cm.game.GameFolderRepository
import com.narutostorm.cm.game.ScanState
import com.narutostorm.cm.runtime.RuntimeRegistry
import com.narutostorm.cm.ui.Screen
import com.narutostorm.cm.ui.components.Banner
import com.narutostorm.cm.ui.components.BannerKind
import com.narutostorm.cm.ui.components.ChakraButton
import com.narutostorm.cm.ui.components.GhostButton
import com.narutostorm.cm.ui.components.KeyValue
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.components.StatusChip
import com.narutostorm.cm.ui.theme.Nscm

@Composable
fun HomeScreen(c: AppContainer, onOpenInventory: () -> Unit, onNavigate: (Screen) -> Unit) {
    val folder by c.folder.state.collectAsState()
    val scanState by c.scan.state.collectAsState()
    val last by c.scan.lastResult.collectAsState()
    val loaded by c.scan.loaded.collectAsState()
    val runtime by c.runtimeStatus.collectAsState()
    var playMessage by remember { mutableStateOf<String?>(null) }

    val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocumentTree()) { uri: Uri? ->
        if (uri != null) {
            c.folder.onTreePicked(uri)
            // Scan otomatis setelah izin diberikan.
            if (c.folder.state.value.access == FolderAccess.OK) c.scan.start(uri)
        }
    }

    // Scan otomatis bila folder aktif tetapi belum ada hasil (atau hasil untuk folder lain).
    LaunchedEffect(folder.access, loaded, folder.config.treeUri) {
        val uri = folder.config.treeUri
        if (loaded && folder.access == FolderAccess.OK && uri != null && !c.scan.isRunning &&
            (last == null || last?.treeUri != uri) && scanState !is ScanState.Cancelled && scanState !is ScanState.Failed
        ) c.scan.start(Uri.parse(uri))
    }

    Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(20.dp)) {
        Hero(Modifier.weight(1.15f).fillMaxHeight())
        Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            when (folder.access) {
                FolderAccess.NOT_SELECTED -> Banner("Pilih folder game ${GameFolderRepository.EXPECTED_PATH} untuk memulai.", BannerKind.INFO)
                FolderAccess.REVOKED, FolderAccess.MISSING -> Banner(folder.access.label, BannerKind.ERROR) {
                    TextButton(onClick = { picker.launch(c.folder.initialPickerUri()) }) { Text("Pilih ulang", color = Nscm.Orange) }
                }
                FolderAccess.OK -> folder.detail?.let { Banner(it, BannerKind.WARNING) }
            }

            NeonCard {
                SectionLabel("Status game")
                Spacer(Modifier.height(8.dp))
                val r = last?.takeIf { it.treeUri == folder.config.treeUri }
                KeyValue("Game", r?.productName ?: if (r != null) "Nama produk tidak ada di EXE" else "Belum terdeteksi")
                KeyValue("Versi terdeteksi", r?.detectedVersion?.let { "$it" } ?: "Tidak terdeteksi", if (r?.detectedVersion != null) Nscm.Cyan else Nscm.TextDim)
                Row(Modifier.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text("Status file", Modifier.width(170.dp), color = Nscm.TextDim, style = MaterialTheme.typography.bodyMedium)
                    val (txt, col) = when {
                        folder.access != FolderAccess.OK -> folder.access.label to Nscm.Error.takeIf { folder.access != FolderAccess.NOT_SELECTED }.let { it ?: Nscm.TextDim }
                        r == null -> "Belum di-scan" to Nscm.TextDim
                        r.status == GameFileStatus.FILES_FOUND -> r.status.label to Nscm.Warning
                        else -> r.status.label to Nscm.Error
                    }
                    StatusChip(txt, col)
                }
                KeyValue("Folder", folder.config.label ?: "-")
                if (r != null) KeyValue("Scan terakhir", "${Format.dateTime(r.startedAt)} · ${r.totalFiles} file · ${Format.bytes(r.totalBytes)}")
                Spacer(Modifier.height(10.dp))

                when (val s = scanState) {
                    is ScanState.Running -> {
                        Text(s.progress.phase, color = Nscm.Cyan, style = MaterialTheme.typography.titleSmall)
                        Spacer(Modifier.height(6.dp))
                        LinearProgressIndicator(Modifier.fillMaxWidth().height(6.dp).clip(RoundedCornerShape(3.dp)), color = Nscm.Cyan, trackColor = Nscm.Outline)
                        Spacer(Modifier.height(6.dp))
                        Text("${s.progress.dirs} folder · ${s.progress.files} file · ${Format.bytes(s.progress.bytes)}", color = Nscm.Text, style = MaterialTheme.typography.bodySmall)
                        Text(s.progress.current, color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall, maxLines = 1)
                        Spacer(Modifier.height(8.dp))
                        GhostButton("Batalkan scan", { c.scan.cancel() }, icon = Icons.Rounded.Close, color = Nscm.Error)
                    }
                    else -> {
                        if (s is ScanState.Failed) Banner("Scan gagal: ${s.message}", BannerKind.ERROR)
                        if (s is ScanState.Cancelled) Banner("Scan dibatalkan (${s.progress.files} file terbaca). Hasil sebelumnya tetap dipakai.", BannerKind.WARNING)
                        if (s is ScanState.Failed || s is ScanState.Cancelled) Spacer(Modifier.height(8.dp))
                        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                            GhostButton(if (folder.config.treeUri == null) "Pilih folder" else "Ganti folder", { picker.launch(c.folder.initialPickerUri()) }, icon = Icons.Rounded.FolderOpen)
                            GhostButton("Scan ulang", { folder.config.treeUri?.let { c.scan.start(Uri.parse(it)) } }, icon = Icons.Rounded.Refresh, enabled = folder.access == FolderAccess.OK)
                            GhostButton("Inventaris", onOpenInventory, icon = Icons.Rounded.Inventory2, enabled = last != null, color = Nscm.OrangeLight)
                        }
                    }
                }
            }

            ActiveProfileCard(c, onNavigate)

            NeonCard(accent = Nscm.Orange) {
                PlayButton { playMessage = c.launcher.play() }
                Spacer(Modifier.height(10.dp))
                val (rt, col) = when (val st = runtime) {
                    RuntimeRegistry.Status.NotInstalled -> "Runtime game belum terpasang" to Nscm.OrangeLight
                    is RuntimeRegistry.Status.Ready -> "Runtime: ${st.runtime.info.name} ${st.runtime.info.version}" to Nscm.Success
                    is RuntimeRegistry.Status.Incompatible -> st.reason to Nscm.Error
                    is RuntimeRegistry.Status.Broken -> st.reason to Nscm.Error
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Box(Modifier.size(10.dp).clip(RoundedCornerShape(5.dp)).background(col))
                    Spacer(Modifier.width(8.dp))
                    Text(rt, color = col, style = MaterialTheme.typography.bodyMedium)
                }
            }
        }
    }

    playMessage?.let { msg ->
        AlertDialog(
            onDismissRequest = { playMessage = null },
            title = { Text(msg) },
            text = {
                Text(
                    if (runtime == RuntimeRegistry.Status.NotInstalled)
                        "Tahap ini hanya berisi launcher. Tidak ada game yang dijalankan dan tidak ada gameplay/FPS yang disimulasikan.\n\n" +
                            "Konfigurasi peluncuran (grafis, kontrol, save, mods, driver) sudah disiapkan untuk runtime native pada tahap berikutnya."
                    else "Lihat Diagnostik untuk detail."
                )
            },
            confirmButton = { TextButton(onClick = { playMessage = null }) { Text("Mengerti", color = Nscm.Orange) } },
            containerColor = Nscm.Surface2,
        )
    }
}

@Composable
private fun Hero(modifier: Modifier) {
    val t = rememberInfiniteTransition(label = "hero")
    val glow by t.animateFloat(0.35f, 0.8f, infiniteRepeatable(tween(2600), RepeatMode.Reverse), label = "glow")
    val shape = RoundedCornerShape(28.dp)
    Box(
        modifier.clip(shape)
            .drawBehind {
                drawRoundRect(Nscm.Cyan.copy(alpha = glow * 0.5f), cornerRadius = CornerRadius(28.dp.toPx()), style = Stroke(3.dp.toPx()))
            }
            .border(1.dp, Brush.linearGradient(listOf(Nscm.Cyan.copy(alpha = glow), Nscm.Orange.copy(alpha = glow * 0.8f))), shape),
    ) {
        Image(painterResource(R.drawable.artwork_main), null, contentScale = ContentScale.Crop, modifier = Modifier.fillMaxSize())
        Box(Modifier.fillMaxSize().background(Brush.verticalGradient(0.55f to Color.Transparent, 1f to Nscm.Bg0.copy(alpha = 0.95f))))
        Column(Modifier.align(Alignment.BottomStart).padding(24.dp)) {
            Text("NS Connections Mobile", style = MaterialTheme.typography.displaySmall.copy(fontSize = 34.sp), color = Nscm.Text)
            Text("Launcher · Xiaomi Pad 6 (Snapdragon 870 / Adreno 650)", color = Nscm.Cyan, style = MaterialTheme.typography.titleMedium)
        }
    }
}

@Composable
private fun PlayButton(onClick: () -> Unit) {
    val t = rememberInfiniteTransition(label = "play")
    val a by t.animateFloat(0.25f, 0.65f, infiniteRepeatable(tween(1400), RepeatMode.Reverse), label = "a")
    Box(Modifier.fillMaxWidth().drawBehind {
        drawRoundRect(Nscm.Orange.copy(alpha = a * 0.6f), cornerRadius = CornerRadius(20.dp.toPx()), style = Stroke(8.dp.toPx()))
    }) {
        ChakraButton("MAIN", onClick, Modifier.fillMaxWidth(), icon = Icons.Rounded.PlayArrow, height = 72.dp)
    }
}

@Composable
private fun ActiveProfileCard(c: AppContainer, onNavigate: (Screen) -> Unit) {
    val g by c.graphics.settings.collectAsState()
    val controls by c.controls.config.collectAsState()
    val saves by c.saves.config.collectAsState()
    val drivers by c.drivers.state.collectAsState()
    val mods by c.mods.state.collectAsState()
    NeonCard(accent = Nscm.OrangeLight) {
        SectionLabel("Profil aktif")
        Spacer(Modifier.height(6.dp))
        @Composable
        fun item(k: String, v: String, s: Screen) = Row(
            Modifier.fillMaxWidth().clip(RoundedCornerShape(10.dp)).clickable { onNavigate(s) }.padding(vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(k, Modifier.width(170.dp), color = Nscm.TextDim)
            Text(v, Modifier.weight(1f), color = Nscm.Text, fontWeight = FontWeight.SemiBold, maxLines = 1)
            Icon(Icons.AutoMirrored.Rounded.ArrowForward, null, tint = Nscm.TextDim, modifier = Modifier.size(18.dp))
        }
        item("Profil save", saves.profiles.firstOrNull { it.id == saves.activeId }?.name ?: "-", Screen.SAVES)
        item("Layout kontrol", controls.layouts.firstOrNull { it.id == controls.activeLayoutId }?.name ?: "-", Screen.CONTROLS)
        item("Preset grafis", g.preset.label, Screen.GRAPHICS)
        item("Driver", drivers.installed.firstOrNull { it.id == drivers.activeId }?.let { "${it.meta.name} ${it.meta.driverVersion}" } ?: DriverRepository.SYSTEM_NAME, Screen.DRIVERS)
        item("Mods aktif", "${mods.mods.count { it.enabled }} dari ${mods.mods.size}", Screen.MODS)
    }
}
