package com.narutostorm.cm.ui.screens

import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.FileDownload
import androidx.compose.material.icons.rounded.FileUpload
import androidx.compose.material.icons.rounded.Fullscreen
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.automirrored.rounded.ViewQuilt
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Tab
import androidx.compose.material3.TabRow
import androidx.compose.material3.TabRowDefaults
import androidx.compose.material3.TabRowDefaults.tabIndicatorOffset
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.Dialog
import androidx.compose.ui.window.DialogProperties
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.controls.ControlType
import com.narutostorm.cm.controls.InputMath
import com.narutostorm.cm.controls.SimState
import com.narutostorm.cm.controls.TouchLayout
import com.narutostorm.cm.controls.TouchSimulator
import com.narutostorm.cm.controls.VirtualInput
import com.narutostorm.cm.core.CreateDocumentInDownloads
import com.narutostorm.cm.core.StorageErrors
import com.narutostorm.cm.core.safeName
import com.narutostorm.cm.ui.components.Banner
import com.narutostorm.cm.ui.components.BannerKind
import com.narutostorm.cm.ui.components.ChoiceChips
import com.narutostorm.cm.ui.components.ConfirmDialog
import com.narutostorm.cm.ui.components.GhostButton
import com.narutostorm.cm.ui.components.LabeledSlider
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.ScreenHeader
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.components.StatusChip
import com.narutostorm.cm.ui.components.TextInputDialog
import com.narutostorm.cm.ui.components.TouchLayoutCanvas
import com.narutostorm.cm.ui.theme.MonoStyle
import com.narutostorm.cm.ui.theme.Nscm
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

@Composable
fun ControlsScreen(c: AppContainer) {
    var tab by rememberSaveable { mutableIntStateOf(0) }
    val tabs = listOf("Editor sentuh", "Simulasi input", "Gamepad", "Bluetooth")
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Kontrol", "Kontrol sentuh arena fighting, simulasi input, dan controller")
        Spacer(Modifier.height(8.dp))
        TabRow(
            selectedTabIndex = tab, containerColor = androidx.compose.ui.graphics.Color.Transparent, contentColor = Nscm.Cyan,
            indicator = { pos -> TabRowDefaults.SecondaryIndicator(Modifier.tabIndicatorOffset(pos[tab]), color = Nscm.Orange) },
        ) {
            tabs.forEachIndexed { i, t ->
                Tab(tab == i, { tab = i }, text = { Text(t, color = if (tab == i) Nscm.Text else Nscm.TextDim, style = MaterialTheme.typography.titleMedium) }, modifier = Modifier.height(52.dp))
            }
        }
        Spacer(Modifier.height(12.dp))
        when (tab) {
            0 -> TouchEditor(c)
            1 -> InputSimulator(c)
            2 -> GamepadPanel(c)
            else -> BluetoothPanel(c)
        }
    }
}

@Composable
private fun LayoutToolbar(c: AppContainer, layouts: List<TouchLayout>, active: TouchLayout, extra: @Composable () -> Unit = {}) {
    val ctx = LocalContext.current
    val scope = rememberCoroutineScope()
    var menu by remember { mutableStateOf(false) }
    var dialog by remember { mutableStateOf<String?>(null) }
    val exporter = rememberLauncherForActivityResult(CreateDocumentInDownloads("application/json")) { uri: Uri? ->
        if (uri != null) scope.launch {
            val r = runCatching {
                withContext(Dispatchers.IO) { ctx.contentResolver.openOutputStream(uri, "wt")?.use { it.write(c.controls.exportJson(active.id).toByteArray()) } ?: error("Tujuan tidak dapat ditulis") }
            }
            c.messages.post(r.fold({ "Layout diekspor." }, { "Ekspor gagal: ${StorageErrors.friendly(it)}" }))
        }
    }
    val importer = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) scope.launch {
            val r = runCatching {
                val text = withContext(Dispatchers.IO) {
                    ctx.contentResolver.openInputStream(uri)?.use { s -> com.narutostorm.cm.core.readLimited(s, 1024 * 1024).decodeToString() } ?: error("File tidak dapat dibuka")
                }
                c.controls.importJson(text)
            }
            c.messages.post(r.fold({ "Layout \"${it.name}\" diimpor (perlu verifikasi)." }, { "Impor gagal: ${it.message}" }))
        }
    }
    Row(Modifier.fillMaxWidth().horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
        Box {
            GhostButton(active.name, { menu = true }, icon = Icons.AutoMirrored.Rounded.ViewQuilt, color = Nscm.OrangeLight)
            DropdownMenu(menu, { menu = false }) {
                layouts.forEach { l -> DropdownMenuItem(text = { Text(l.name + if (l.id == active.id) "  ✓" else "") }, onClick = { c.controls.setActive(l.id); menu = false }) }
            }
        }
        extra()
        GhostButton("Duplikat", { dialog = "dup" }, icon = Icons.Rounded.ContentCopy)
        GhostButton("Ganti nama", { dialog = "rename" }, icon = Icons.Rounded.Edit)
        GhostButton("Reset", { dialog = "reset" }, icon = Icons.Rounded.RestartAlt)
        GhostButton("Hapus", { dialog = "delete" }, icon = Icons.Rounded.Delete, enabled = layouts.size > 1, color = Nscm.Error)
        GhostButton("Impor", { importer.launch(arrayOf("application/json", "text/plain", "application/octet-stream")) }, icon = Icons.Rounded.FileUpload)
        GhostButton("Ekspor", { exporter.launch("layout-${safeName(active.name)}.json") }, icon = Icons.Rounded.FileDownload)
    }
    when (dialog) {
        "dup" -> TextInputDialog("Duplikat layout", active.name + " (salinan)", "Buat", { c.controls.duplicate(active.id, it) }) { dialog = null }
        "rename" -> TextInputDialog("Ganti nama layout", active.name, onConfirm = { c.controls.rename(active.id, it) }) { dialog = null }
        "reset" -> ConfirmDialog("Reset layout?", "Posisi, ukuran, dan label \"${active.name}\" dikembalikan ke profil awal.", "Reset", onConfirm = { c.controls.reset(active.id) }) { dialog = null }
        "delete" -> ConfirmDialog("Hapus layout?", "\"${active.name}\" akan dihapus. Ekspor dulu bila ingin menyimpannya.", "Hapus", danger = true,
            onConfirm = { c.controls.delete(active.id) }) { dialog = null }
    }
}

@Composable
private fun TouchEditor(c: AppContainer) {
    val cfg by c.controls.config.collectAsState()
    val active = cfg.layouts.first { it.id == cfg.activeLayoutId }
    var selected by remember(active.id) { mutableStateOf<String?>(null) }
    var addMenu by remember { mutableStateOf(false) }
    Column(Modifier.fillMaxSize()) {
        LayoutToolbar(c, cfg.layouts, active) {
            Box {
                com.narutostorm.cm.ui.components.ChakraButton("Tambah", { addMenu = true }, icon = Icons.Rounded.Add, height = 48.dp)
                DropdownMenu(addMenu, { addMenu = false }) {
                    ControlType.entries.forEach { t ->
                        DropdownMenuItem(text = { Text(t.label) }, onClick = { selected = c.controls.addControl(active.id, t).id; addMenu = false })
                    }
                }
            }
        }
        Spacer(Modifier.height(10.dp))
        if (!active.verified) Banner("Pemetaan aksi Storm Connections pada layout ini adalah profil awal dan perlu diverifikasi saat runtime tersedia.", BannerKind.PENDING)
        Spacer(Modifier.height(10.dp))
        Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            Box(Modifier.weight(1f).fillMaxHeight(), contentAlignment = Alignment.TopCenter) {
                TouchLayoutCanvas(
                    active, Modifier.fillMaxWidth().aspectRatio(16f / 10f), selectedId = selected, editable = true,
                    onSelect = { selected = it },
                    onMoved = { ctl, x, y -> c.controls.updateControl(active.id, ctl.copy(x = x, y = y)) },
                )
            }
            NeonCard(Modifier.width(330.dp).fillMaxHeight()) {
                Column(Modifier.verticalScroll(rememberScrollState())) {
                    val ctl = active.controls.firstOrNull { it.id == selected }
                    if (ctl == null) {
                        SectionLabel("Properti")
                        Spacer(Modifier.height(8.dp))
                        Text("Ketuk kontrol untuk memilih, seret untuk memindahkan. Perubahan tersimpan otomatis.", color = Nscm.TextDim)
                        Spacer(Modifier.height(12.dp))
                        Text("${active.controls.size} kontrol · ${active.controls.groupBy { it.type }.map { "${it.value.size} ${it.key.label.lowercase()}" }.joinToString()}", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                        if (active.note.isNotBlank()) { Spacer(Modifier.height(8.dp)); Text(active.note, color = Nscm.OrangeLight, style = MaterialTheme.typography.bodySmall) }
                        return@Column
                    }
                    SectionLabel(ctl.type.label)
                    Spacer(Modifier.height(8.dp))
                    var label by remember(ctl.id) { mutableStateOf(ctl.label) }
                    OutlinedTextField(label, {
                        label = it.take(16)
                        c.controls.updateControl(active.id, ctl.copy(label = label))
                    }, label = { Text("Label") }, singleLine = true, modifier = Modifier.fillMaxWidth())
                    Spacer(Modifier.height(10.dp))
                    Text("Input virtual", color = Nscm.TextDim)
                    Spacer(Modifier.height(6.dp))
                    ChoiceChips(VirtualInput.forType.getValue(ctl.type), ctl.input, { it.short }) { c.controls.updateControl(active.id, ctl.copy(input = it)) }
                    Spacer(Modifier.height(10.dp))
                    Text("Ukuran", color = Nscm.TextDim)
                    var scale by remember(ctl.id, ctl.scale) { mutableStateOf(ctl.scale) }
                    LabeledSlider(scale, 0.5f..2.5f, 19, { "${(it * 100).toInt()}%" }, onChange = { scale = it }) { c.controls.updateControl(active.id, ctl.copy(scale = scale)) }
                    Text("Transparansi (opasitas)", color = Nscm.TextDim)
                    var op by remember(ctl.id, ctl.opacity) { mutableStateOf(ctl.opacity) }
                    LabeledSlider(op, 0.1f..1f, 8, { "${(it * 100).toInt()}%" }, onChange = { op = it }) { c.controls.updateControl(active.id, ctl.copy(opacity = op)) }
                    if (ctl.type == ControlType.ANALOG_STICK) {
                        Text("Deadzone", color = Nscm.TextDim)
                        var dz by remember(ctl.id, ctl.deadzone) { mutableStateOf(ctl.deadzone) }
                        LabeledSlider(dz, 0f..0.5f, 9, { "${(it * 100).toInt()}%" }, onChange = { dz = it }) { c.controls.updateControl(active.id, ctl.copy(deadzone = dz)) }
                        Text("Sensitivitas", color = Nscm.TextDim)
                        var sens by remember(ctl.id, ctl.sensitivity) { mutableStateOf(ctl.sensitivity) }
                        LabeledSlider(sens, 0.5f..2f, 14, { "×" + "%.1f".format(it) }, onChange = { sens = it }) { c.controls.updateControl(active.id, ctl.copy(sensitivity = sens)) }
                    }
                    Text("Posisi: ${(ctl.x * 100).toInt()}%, ${(ctl.y * 100).toInt()}%", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                    Spacer(Modifier.height(12.dp))
                    GhostButton("Hapus kontrol", { c.controls.removeControl(active.id, ctl.id); selected = null }, icon = Icons.Rounded.Delete, color = Nscm.Error)
                }
            }
        }
    }
}

@Composable
private fun InputSimulator(c: AppContainer) {
    val cfg by c.controls.config.collectAsState()
    val active = cfg.layouts.first { it.id == cfg.activeLayoutId }
    var sim by remember { mutableStateOf(SimState()) }
    var maxPointers by remember { mutableIntStateOf(0) }
    val combos = remember { mutableStateListOf<String>() }
    var fullscreen by remember { mutableStateOf(false) }

    DisposableEffect(Unit) {
        onDispose { runCatching { c.diagnostics.saveInputSummary(c.gamepads.sessionLog.summary()) } }
    }
    val onState: (SimState) -> Unit = { s ->
        val buttons = s.pressedInputs.filter { it != VirtualInput.LEFT_STICK && it != VirtualInput.RIGHT_STICK }
        val prev = sim.pressedInputs.filter { it != VirtualInput.LEFT_STICK && it != VirtualInput.RIGHT_STICK }
        var combo: String? = null
        if (buttons.size >= 2 && buttons.toSet() != prev.toSet()) {
            combo = InputMath.comboLabel(buttons)
            combos.add(0, combo)
            if (combos.size > 10) combos.removeAt(combos.lastIndex)
        }
        maxPointers = maxOf(maxPointers, s.pointers)
        c.gamepads.sessionLog.touch(s.pointers, s.pressedInputs, combo, s.sticks.values.maxOfOrNull { it.processed.length } ?: 0f)
        sim = s
    }

    Column(Modifier.fillMaxSize()) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            Banner("Simulasi tanpa menjalankan game. Uji multitouch, kombinasi tombol, dan stik dengan layout \"${active.name}\".", BannerKind.INFO, Modifier.weight(1f))
            GhostButton("Layar penuh", { fullscreen = true }, icon = Icons.Rounded.Fullscreen, color = Nscm.OrangeLight)
        }
        Spacer(Modifier.height(10.dp))
        Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
            Box(Modifier.weight(1f).fillMaxHeight(), contentAlignment = Alignment.TopCenter) {
                SimulatorSurface(active, sim, onState, Modifier.fillMaxWidth().aspectRatio(16f / 10f), fullScreenScale = false)
            }
            SimHud(sim, maxPointers, combos, Modifier.width(330.dp).fillMaxHeight())
        }
    }
    if (fullscreen) {
        Dialog({ fullscreen = false }, DialogProperties(usePlatformDefaultWidth = false, decorFitsSystemWindows = false)) {
            Box(Modifier.fillMaxSize().background(Nscm.Bg0)) {
                SimulatorSurface(active, sim, onState, Modifier.fillMaxSize(), fullScreenScale = true)
                Row(Modifier.align(Alignment.TopCenter).padding(top = 64.dp), horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically) {
                    StatusChip("Sentuhan: ${sim.pointers} (maks $maxPointers)", Nscm.Cyan)
                    StatusChip(sim.pressedInputs.joinToString(" ") { it.short }.ifEmpty { "—" }, Nscm.Orange)
                    GhostButton("Tutup", { fullscreen = false }, icon = Icons.Rounded.Close)
                }
            }
        }
    }
}

@Composable
private fun SimulatorSurface(layout: TouchLayout, sim: SimState, onState: (SimState) -> Unit, modifier: Modifier, fullScreenScale: Boolean) {
    val engine = remember(layout.id) { TouchSimulator(emptyList()) }
    val latestOnState by androidx.compose.runtime.rememberUpdatedState(onState)
    TouchLayoutCanvas(layout, modifier, sim = sim, fullScreenScale = fullScreenScale) { g ->
        engine.setGeometry(g)
        Box(
            Modifier.fillMaxSize().pointerInput(layout.id) {
                awaitPointerEventScope {
                    while (true) {
                        val ev = awaitPointerEvent()
                        for (ch in ev.changes) {
                            val id = ch.id.value
                            when {
                                ch.pressed && !ch.previousPressed -> engine.down(id, ch.position.x, ch.position.y)
                                ch.pressed -> engine.move(id, ch.position.x, ch.position.y)
                                else -> engine.up(id)
                            }
                            ch.consume()
                        }
                        latestOnState(engine.state())
                    }
                }
            },
        )
    }
}

@Composable
private fun SimHud(sim: SimState, maxPointers: Int, combos: List<String>, modifier: Modifier) {
    NeonCard(modifier) {
        Column(Modifier.verticalScroll(rememberScrollState())) {
            SectionLabel("Hasil simulasi")
            Spacer(Modifier.height(8.dp))
            Text("Sentuhan aktif: ${sim.pointers} · maksimum: $maxPointers", color = Nscm.Text)
            Spacer(Modifier.height(10.dp))
            Text("Input aktif", color = Nscm.TextDim)
            Spacer(Modifier.height(6.dp))
            Row(Modifier.horizontalScroll(rememberScrollState()), horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                if (sim.pressedInputs.isEmpty()) Text("—", color = Nscm.TextDim)
                sim.pressedInputs.forEach { StatusChip(it.short, Nscm.Orange) }
            }
            Spacer(Modifier.height(10.dp))
            Text("Stik analog", color = Nscm.TextDim)
            if (sim.sticks.isEmpty()) Text("—", color = Nscm.TextDim)
            sim.sticks.forEach { (id, st) ->
                Text("$id mentah  x=${"%+.2f".format(st.raw.x)} y=${"%+.2f".format(st.raw.y)}", style = MonoStyle, color = Nscm.TextDim)
                Text("$id olahan  x=${"%+.2f".format(st.processed.x)} y=${"%+.2f".format(st.processed.y)} |${"%.2f".format(st.processed.length)}|", style = MonoStyle, color = Nscm.Cyan)
            }
            sim.dpad.forEach { (id, d) -> Text("$id: ${d.name}", style = MonoStyle, color = Nscm.Cyan) }
            Spacer(Modifier.height(10.dp))
            Text("Kombinasi terakhir", color = Nscm.TextDim)
            if (combos.isEmpty()) Text("Tekan dua tombol atau lebih bersamaan.", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
            combos.forEach { Text(it, color = Nscm.OrangeLight, style = MonoStyle) }
        }
    }
}
