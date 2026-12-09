package com.narutostorm.cm.ui.screens

import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.provider.Settings
import android.view.KeyEvent
import android.view.MotionEvent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.BluetoothSearching
import androidx.compose.material.icons.rounded.Bluetooth
import androidx.compose.material.icons.rounded.Link
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Stop
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.controls.InputMath
import com.narutostorm.cm.controls.Vec2
import com.narutostorm.cm.controls.VirtualInput
import com.narutostorm.cm.gamepad.BtGuess
import com.narutostorm.cm.gamepad.ControllerProfile
import com.narutostorm.cm.gamepad.GamepadInfo
import com.narutostorm.cm.gamepad.LiveInput
import com.narutostorm.cm.ui.components.Banner
import com.narutostorm.cm.ui.components.BannerKind
import com.narutostorm.cm.ui.components.ChakraButton
import com.narutostorm.cm.ui.components.GhostButton
import com.narutostorm.cm.ui.components.KeyValue
import com.narutostorm.cm.ui.components.LabeledSlider
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.components.StatusChip
import com.narutostorm.cm.ui.theme.MonoStyle
import com.narutostorm.cm.ui.theme.Nscm

@Composable
fun GamepadPanel(c: AppContainer) {
    val devices by c.gamepads.devices.collectAsState()
    val live by c.gamepads.live.collectAsState()
    val profiles by c.gamepads.profiles.collectAsState()
    var selected by remember { mutableStateOf<String?>(null) }
    var remapTarget by remember { mutableStateOf<VirtualInput?>(null) }

    DisposableEffect(Unit) {
        c.gamepads.captureMode = true
        c.gamepads.refreshAll()
        onDispose {
            c.gamepads.captureMode = false
            runCatching { c.diagnostics.saveInputSummary(c.gamepads.sessionLog.summary()) }
        }
    }
    val dev = devices.firstOrNull { it.descriptor == selected } ?: devices.firstOrNull { it.connected }
    if (devices.isEmpty()) {
        Banner("Tidak ada gamepad terdeteksi. Hubungkan controller lewat USB-OTG atau pasangkan via tab Bluetooth. Keyboard, mouse, dan headset tidak dihitung sebagai gamepad.", BannerKind.INFO)
        return
    }
    Row(Modifier.fillMaxSize(), horizontalArrangement = Arrangement.spacedBy(14.dp)) {
        LazyColumn(Modifier.width(300.dp).fillMaxHeight(), verticalArrangement = Arrangement.spacedBy(10.dp)) {
            items(devices, key = { it.descriptor }) { d ->
                val sel = d.descriptor == dev?.descriptor
                NeonCard(Modifier.fillMaxWidth().clickable { selected = d.descriptor }, accent = if (sel) Nscm.Orange else Nscm.Cyan, padding = 14.dp) {
                    Text(d.name, color = Nscm.Text, style = MaterialTheme.typography.titleMedium, maxLines = 2)
                    Spacer(Modifier.height(6.dp))
                    Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        StatusChip(if (d.connected) "Terhubung" else "Terputus", if (d.connected) Nscm.Success else Nscm.Error)
                        StatusChip(d.connection.label.substringBefore(" ("), Nscm.Cyan)
                    }
                    Spacer(Modifier.height(4.dp))
                    Text("VID:PID ${d.vidPid} · ${d.axes.size} sumbu · ${d.supportedButtons.size} tombol", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                }
            }
        }
        if (dev == null) return@Row
        val profile = profiles.profiles.firstOrNull { it.descriptor == dev.descriptor } ?: ControllerProfile(dev.descriptor, dev.name)
        val st = live[dev.deviceId] ?: LiveInput()
        Column(Modifier.weight(1f).fillMaxHeight().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(12.dp)) {
            NeonCard {
                SectionLabel("Tes input · ${dev.name}")
                Spacer(Modifier.height(8.dp))
                if (!dev.connected) Banner("Controller terputus. Hubungkan kembali untuk menguji.", BannerKind.WARNING)
                Row(horizontalArrangement = Arrangement.spacedBy(24.dp), verticalAlignment = Alignment.CenterVertically) {
                    StickView("Stik kiri", axis(st, MotionEvent.AXIS_X), axis(st, MotionEvent.AXIS_Y), profile.stickDeadzone)
                    StickView("Stik kanan", axis(st, MotionEvent.AXIS_Z), axis(st, MotionEvent.AXIS_RZ) * if (profile.invertRightY) -1 else 1, profile.stickDeadzone)
                    Column(Modifier.weight(1f)) {
                        TriggerBar("LT", maxOf(axis(st, MotionEvent.AXIS_LTRIGGER), axis(st, MotionEvent.AXIS_BRAKE)))
                        TriggerBar("RT", maxOf(axis(st, MotionEvent.AXIS_RTRIGGER), axis(st, MotionEvent.AXIS_GAS)))
                        Text("Hat: x=${"%+.0f".format(axis(st, MotionEvent.AXIS_HAT_X))} y=${"%+.0f".format(axis(st, MotionEvent.AXIS_HAT_Y))}", style = MonoStyle, color = Nscm.TextDim)
                        Text("Tombol terakhir: ${st.lastKey ?: "-"}", style = MonoStyle, color = Nscm.TextDim)
                        Text("Event: ${st.eventCount}", style = MonoStyle, color = Nscm.TextDim)
                    }
                }
                Spacer(Modifier.height(10.dp))
                ButtonGrid(st.pressedKeys.mapNotNull(profile::inputFor).toSet())
            }
            NeonCard(accent = Nscm.Orange) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    SectionLabel("Remapping (profil per controller)", Modifier.weight(1f))
                    GhostButton("Reset profil", { c.gamepads.resetProfile(dev.descriptor) }, icon = Icons.Rounded.RestartAlt, color = Nscm.OrangeLight)
                }
                Text("Disimpan untuk perangkat ini (descriptor). Pemetaan ke aksi game diverifikasi saat runtime tersedia.", color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
                Spacer(Modifier.height(8.dp))
                ControllerProfile.REMAPPABLE.chunked(2).forEach { pair ->
                    Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                        pair.forEach { vi ->
                            Row(Modifier.weight(1f).padding(vertical = 3.dp), verticalAlignment = Alignment.CenterVertically) {
                                Text(vi.short, Modifier.width(64.dp), color = Nscm.Text)
                                Text(profile.keyFor(vi)?.let { KeyEvent.keyCodeToString(it).removePrefix("KEYCODE_") } ?: "—", Modifier.weight(1f), style = MonoStyle, color = Nscm.Cyan)
                                TextButton(onClick = { remapTarget = vi }) { Text("Ubah", color = Nscm.Orange) }
                            }
                        }
                    }
                }
                Spacer(Modifier.height(6.dp))
                Text("Deadzone stik", color = Nscm.TextDim)
                var dz by remember(dev.descriptor, profile.stickDeadzone) { mutableStateOf(profile.stickDeadzone) }
                LabeledSlider(dz, 0f..0.4f, 7, { "${(it * 100).toInt()}%" }, onChange = { dz = it }) { c.gamepads.saveProfile(profile.copy(stickDeadzone = dz)) }
                com.narutostorm.cm.ui.components.ToggleRow("Balik sumbu Y stik kanan", profile.invertRightY) { c.gamepads.saveProfile(profile.copy(invertRightY = it)) }
            }
            NeonCard {
                SectionLabel("Info perangkat")
                KeyValue("Koneksi", dev.connection.label)
                KeyValue("Descriptor", dev.descriptor.take(24) + "…")
                KeyValue("Getaran", if (dev.hasVibrator) "Ada" else "Tidak ada")
                KeyValue("Sumbu", dev.axes.joinToString { MotionEvent.axisToString(it).removePrefix("AXIS_") })
            }
        }
    }

    remapTarget?.let { target ->
        val d = dev
        LaunchedEffect(target, d?.deviceId) {
            if (d == null) return@LaunchedEffect
            c.gamepads.keyDowns.collect { (id, code) ->
                if (id == d.deviceId) {
                    c.gamepads.saveProfile(c.gamepads.profileFor(d.descriptor, d.name).remap(target, code))
                    c.messages.post("${target.short} → ${KeyEvent.keyCodeToString(code).removePrefix("KEYCODE_")}")
                    remapTarget = null
                }
            }
        }
        AlertDialog(
            onDismissRequest = { remapTarget = null },
            title = { Text("Ubah ${target.short}") },
            text = { Text("Tekan tombol pada ${d?.name ?: "controller"} untuk input ${target.short}.") },
            confirmButton = { TextButton(onClick = { remapTarget = null }) { Text("Batal") } },
            containerColor = Nscm.Surface2,
        )
    }
}

private fun axis(st: LiveInput, a: Int) = st.axes[a] ?: 0f

@Composable
private fun StickView(label: String, x: Float, y: Float, dz: Float) {
    val p = InputMath.applyDeadzone(Vec2(x, y), dz, 1f)
    Column(horizontalAlignment = Alignment.CenterHorizontally) {
        Canvas(Modifier.size(120.dp)) {
            val r = size.minDimension / 2
            drawCircle(Nscm.Bg0, r)
            drawCircle(Nscm.Outline, r, style = Stroke(2.dp.toPx()))
            drawCircle(Nscm.Outline.copy(alpha = 0.6f), r * dz, style = Stroke(1.dp.toPx()))
            drawCircle(Nscm.TextDim, 5.dp.toPx(), center + Offset(x * r, y * r))
            drawCircle(Nscm.Cyan, 10.dp.toPx(), center + Offset(p.x * r, p.y * r))
        }
        Text(label, color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall)
        Text("${"%+.2f".format(x)}, ${"%+.2f".format(y)}", style = MonoStyle, color = Nscm.Text)
    }
}

@Composable
private fun TriggerBar(label: String, v: Float) {
    Row(Modifier.padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.width(32.dp), color = Nscm.Text)
        Box(Modifier.weight(1f).height(12.dp).clip(RoundedCornerShape(6.dp)).background(Nscm.Outline)) {
            Box(Modifier.fillMaxWidth(v.coerceIn(0f, 1f)).height(12.dp).background(Nscm.Orange))
        }
        Text(" ${(v * 100).toInt()}%", Modifier.width(52.dp), style = MonoStyle, color = Nscm.TextDim)
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ButtonGrid(pressed: Set<VirtualInput>) {
    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        ControllerProfile.REMAPPABLE.forEach { vi ->
            val on = vi in pressed
            Box(
                Modifier.size(width = 64.dp, height = 44.dp).clip(RoundedCornerShape(12.dp))
                    .background(if (on) Nscm.Orange else Nscm.Bg0.copy(alpha = 0.6f))
                    .border(1.dp, if (on) Nscm.OrangeLight else Nscm.Outline, RoundedCornerShape(12.dp)),
                contentAlignment = Alignment.Center,
            ) { Text(vi.short, color = if (on) Nscm.Bg0 else Nscm.Text) }
        }
    }
}

@Composable
fun BluetoothPanel(c: AppContainer) {
    val ctx = LocalContext.current
    val bt = c.bluetooth
    val st by bt.state.collectAsState()
    var granted by remember { mutableStateOf(bt.hasPermissions()) }
    val perm = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        granted = bt.hasPermissions()
        if (granted) bt.refreshBonded() else c.messages.post("Izin Bluetooth ditolak. Pairing tetap bisa lewat Pengaturan Android.")
    }
    val enable = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { bt.refreshBonded() }
    DisposableEffect(granted) {
        if (granted) bt.attach()
        onDispose { bt.detach() }
    }
    Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(12.dp)) {
        Banner("Daftar ini hanya perkiraan jenis perangkat dari kelas Bluetooth. Perangkat baru dianggap gamepad setelah Android melaporkannya sebagai input gamepad (lihat tab Gamepad).", BannerKind.INFO)
        if (!st.adapterPresent) { Banner("Perangkat ini tidak memiliki Bluetooth.", BannerKind.ERROR); return@Column }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically) {
            if (!granted) ChakraButton("Izinkan Bluetooth", { perm.launch(bt.requiredPermissions()) }, icon = Icons.Rounded.Bluetooth, height = 48.dp)
            else if (!st.enabled) ChakraButton("Nyalakan Bluetooth", {
                runCatching { enable.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE)) }
            }, icon = Icons.Rounded.Bluetooth, height = 48.dp)
            else if (st.discovering) GhostButton("Hentikan pencarian", { bt.stopDiscovery() }, icon = Icons.Rounded.Stop, color = Nscm.Error)
            else ChakraButton("Cari controller", { bt.startDiscovery() }, icon = Icons.AutoMirrored.Rounded.BluetoothSearching, height = 48.dp)
            GhostButton("Pengaturan Bluetooth Android", { runCatching { ctx.startActivity(Intent(Settings.ACTION_BLUETOOTH_SETTINGS)) } }, icon = Icons.Rounded.Settings)
        }
        st.message?.let { Text(it, color = Nscm.OrangeLight) }
        LazyColumn(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            items(st.devices, key = { it.address }) { d ->
                NeonCard(Modifier.fillMaxWidth(), accent = if (d.guess == BtGuess.GAMEPAD) Nscm.Orange else Nscm.Outline, padding = 12.dp) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Column(Modifier.weight(1f)) {
                            Text(d.name, color = Nscm.Text, style = MaterialTheme.typography.titleMedium)
                            Text(d.address, style = MonoStyle, color = Nscm.TextDim)
                        }
                        StatusChip(d.guess.label, if (d.guess == BtGuess.GAMEPAD) Nscm.Orange else Nscm.TextDim)
                        Spacer(Modifier.width(8.dp))
                        when {
                            d.bonded -> StatusChip("Terpasang", Nscm.Success)
                            d.bonding -> StatusChip("Memasangkan…", Nscm.Warning)
                            else -> GhostButton("Pasangkan", { bt.pair(d.address) }, icon = Icons.Rounded.Link)
                        }
                    }
                }
            }
        }
    }
}
