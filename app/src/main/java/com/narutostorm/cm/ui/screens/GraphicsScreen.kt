package com.narutostorm.cm.ui.screens

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.Undo
import androidx.compose.material.icons.rounded.RestartAlt
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.graphics.AntiAliasing
import com.narutostorm.cm.graphics.AspectMode
import com.narutostorm.cm.graphics.FramePacing
import com.narutostorm.cm.graphics.GraphicsCapabilityMap as Cap
import com.narutostorm.cm.graphics.GraphicsPreset
import com.narutostorm.cm.graphics.GraphicsPresets
import com.narutostorm.cm.graphics.GraphicsSettings
import com.narutostorm.cm.graphics.InternalResolution
import com.narutostorm.cm.graphics.Quality3
import com.narutostorm.cm.graphics.ShadowQuality
import com.narutostorm.cm.runtime.CapabilityGate
import com.narutostorm.cm.runtime.RuntimeCapability
import com.narutostorm.cm.runtime.RuntimeRegistry
import com.narutostorm.cm.ui.components.Banner
import com.narutostorm.cm.ui.components.BannerKind
import com.narutostorm.cm.ui.components.ChoiceChips
import com.narutostorm.cm.ui.components.GhostButton
import com.narutostorm.cm.ui.components.LabeledSlider
import com.narutostorm.cm.ui.components.NeonCard
import com.narutostorm.cm.ui.components.ScreenHeader
import com.narutostorm.cm.ui.components.SectionLabel
import com.narutostorm.cm.ui.components.SettingBlock
import com.narutostorm.cm.ui.components.ToggleRow
import com.narutostorm.cm.ui.theme.Nscm

@Composable
fun GraphicsScreen(c: AppContainer) {
    val s by c.graphics.settings.collectAsState()
    val rt by c.runtimeStatus.collectAsState()
    val info = (rt as? RuntimeRegistry.Status.Ready)?.runtime?.info
    val snapshot = remember { c.graphics.settings.value }
    fun av(cap: RuntimeCapability) = CapabilityGate.availability(info, cap)
    fun ed(cap: RuntimeCapability) = CapabilityGate.isEditable(av(cap))
    val edit: ((GraphicsSettings) -> GraphicsSettings) -> Unit = { c.graphics.edit(it) }

    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Grafis", "Profil grafis untuk runtime · layar Pad 6 2880×1800 (16:10)") {
            GhostButton("Urungkan sesi ini", { c.graphics.restore(snapshot) }, icon = Icons.AutoMirrored.Rounded.Undo, enabled = s != snapshot)
            GhostButton("Pulihkan bawaan", { c.graphics.applyPreset(GraphicsPreset.BALANCED) }, icon = Icons.Rounded.RestartAlt, color = Nscm.OrangeLight)
        }
        Spacer(Modifier.height(12.dp))
        Banner(
            if (info == null) "Pengaturan tersimpan sekarang, tetapi penerapannya membutuhkan runtime game. Belum ada efek apa pun pada game."
            else "Opsi yang tidak didukung runtime ${info.name} dinonaktifkan otomatis.",
            if (info == null) BannerKind.PENDING else BannerKind.INFO,
        )
        Spacer(Modifier.height(12.dp))
        Column(Modifier.fillMaxSize().verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(14.dp)) {
            NeonCard(accent = Nscm.Orange) {
                SectionLabel("Preset")
                Spacer(Modifier.height(8.dp))
                ChoiceChips(GraphicsPreset.entries.toList(), s.preset, { it.label }) { c.graphics.applyPreset(it) }
                Spacer(Modifier.height(8.dp))
                val w = s.internalResolution.widthFor(s.aspect)
                val rw = (w * s.renderScale).toInt()
                val rh = (s.internalResolution.height * s.renderScale).toInt()
                Text("Target: ${w}×${s.internalResolution.height} (${s.aspect.label}) · render 3D ±${rw}×${rh} · batas ${s.fpsLimit} FPS", color = Nscm.TextDim, style = MaterialTheme.typography.bodyMedium)
                if (s.preset == GraphicsPreset.CUSTOM) Text("Kustom: nilai berbeda dari preset mana pun.", color = Nscm.OrangeLight, style = MaterialTheme.typography.bodySmall)
            }
            Row(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                    SettingBlock("Resolusi internal", av(Cap.internalResolution)) {
                        ChoiceChips(InternalResolution.entries.toList(), s.internalResolution, { it.label }, ed(Cap.internalResolution)) { v -> edit { it.copy(internalResolution = v) } }
                    }
                    SettingBlock("Render scale", av(Cap.renderScale), description = "Skala render 3D relatif resolusi internal.") {
                        var local by remember(s.renderScale) { mutableFloatStateOf(s.renderScale) }
                        LabeledSlider(local, 0.5f..1f, 9, { "${(it * 100).toInt()}%" }, ed(Cap.renderScale), { local = (Math.round(it * 20) / 20f) }) {
                            edit { it.copy(renderScale = local) }
                        }
                    }
                    SettingBlock("Rasio layar", av(Cap.aspect), description = "Asli = mengikuti game; 16:10 = penuh di Pad 6; 16:9 = letterbox.") {
                        ChoiceChips(AspectMode.entries.toList(), s.aspect, { it.label }, ed(Cap.aspect)) { v -> edit { it.copy(aspect = v) } }
                    }
                    SettingBlock("Batas FPS", av(Cap.fps)) {
                        ChoiceChips(GraphicsSettings.FPS_OPTIONS, s.fpsLimit, { "$it" }, ed(Cap.fps)) { v -> edit { it.copy(fpsLimit = v) } }
                    }
                    SettingBlock("Sinkronisasi", null) {
                        Row { Text("VSync", color = Nscm.TextDim, modifier = Modifier.weight(1f)); com.narutostorm.cm.ui.components.AvailabilityBadge(av(Cap.vsync)) }
                        ToggleRow("VSync", s.vsync, ed(Cap.vsync)) { v -> edit { it.copy(vsync = v) } }
                        Spacer(Modifier.height(6.dp))
                        Row { Text("Frame pacing", color = Nscm.TextDim, modifier = Modifier.weight(1f)); com.narutostorm.cm.ui.components.AvailabilityBadge(av(Cap.pacing)) }
                        Spacer(Modifier.height(6.dp))
                        ChoiceChips(FramePacing.entries.toList(), s.framePacing, { it.label }, ed(Cap.pacing)) { v -> edit { it.copy(framePacing = v) } }
                    }
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                    SettingBlock("Kualitas tekstur", av(Cap.texture)) {
                        ChoiceChips(Quality3.entries.toList(), s.textureQuality, { it.label }, ed(Cap.texture)) { v -> edit { it.copy(textureQuality = v) } }
                    }
                    SettingBlock("Anti-aliasing", av(Cap.aa)) {
                        ChoiceChips(AntiAliasing.entries.toList(), s.antiAliasing, { it.label }, ed(Cap.aa)) { v -> edit { it.copy(antiAliasing = v) } }
                    }
                    SettingBlock("Anisotropic filtering", av(Cap.aniso)) {
                        ChoiceChips(GraphicsSettings.ANISO_OPTIONS, s.anisotropic, { if (it == 1) "Mati" else "${it}x" }, ed(Cap.aniso)) { v -> edit { it.copy(anisotropic = v) } }
                    }
                    SettingBlock("Bayangan", av(Cap.shadows)) {
                        ChoiceChips(ShadowQuality.entries.toList(), s.shadows, { it.label }, ed(Cap.shadows)) { v -> edit { it.copy(shadows = v) } }
                    }
                    SettingBlock("Efek pasca-proses", null) {
                        Row { Text("Bloom", color = Nscm.TextDim, modifier = Modifier.weight(1f)); com.narutostorm.cm.ui.components.AvailabilityBadge(av(Cap.bloom)) }
                        ToggleRow("Bloom", s.bloom, ed(Cap.bloom)) { v -> edit { it.copy(bloom = v) } }
                        Row { Text("Motion blur", color = Nscm.TextDim, modifier = Modifier.weight(1f)); com.narutostorm.cm.ui.components.AvailabilityBadge(av(Cap.motionBlur)) }
                        ToggleRow("Motion blur", s.motionBlur, ed(Cap.motionBlur)) { v -> edit { it.copy(motionBlur = v) } }
                    }
                    SettingBlock("Kualitas efek (jutsu/partikel)", av(Cap.effects)) {
                        ChoiceChips(Quality3.entries.toList(), s.effects, { it.label }, ed(Cap.effects)) { v -> edit { it.copy(effects = v) } }
                    }
                }
            }
            Text(
                "Preset: Hemat = ${GraphicsPresets.saver.internalResolution.label}/${GraphicsPresets.saver.fpsLimit} FPS · Seimbang = ${GraphicsPresets.balanced.internalResolution.label}/${GraphicsPresets.balanced.fpsLimit} FPS · Kualitas = ${GraphicsPresets.quality.internalResolution.label}/${GraphicsPresets.quality.fpsLimit} FPS. Nilai ini adalah titik awal, bukan hasil pengukuran game.",
                color = Nscm.TextDim, style = MaterialTheme.typography.bodySmall, modifier = Modifier.fillMaxWidth(),
            )
            Spacer(Modifier.height(24.dp))
        }
    }
}
