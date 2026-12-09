package com.narutostorm.cm.ui.components

import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Error
import androidx.compose.material.icons.rounded.HourglassTop
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Block
import androidx.compose.material.icons.rounded.Warning
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.FilterChip
import androidx.compose.material3.FilterChipDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.scale
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.narutostorm.cm.runtime.OptionAvailability
import com.narutostorm.cm.ui.theme.Nscm

@Composable
fun NeonCard(
    modifier: Modifier = Modifier,
    accent: Color = Nscm.Cyan,
    padding: Dp = 18.dp,
    content: @Composable ColumnScope.() -> Unit,
) {
    val shape = RoundedCornerShape(20.dp)
    Column(
        modifier
            .clip(shape)
            .background(Brush.verticalGradient(listOf(Nscm.Surface2.copy(alpha = 0.92f), Nscm.Surface.copy(alpha = 0.92f))))
            .border(BorderStroke(1.dp, Brush.linearGradient(listOf(accent.copy(alpha = 0.55f), Nscm.Outline.copy(alpha = 0.4f), accent.copy(alpha = 0.15f)))), shape)
            .padding(padding),
        content = content,
    )
}

@Composable
fun ScreenHeader(title: String, subtitle: String? = null, modifier: Modifier = Modifier, trailing: @Composable RowScope.() -> Unit = {}) {
    Row(modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Column(Modifier.weight(1f)) {
            Text(title, style = MaterialTheme.typography.headlineMedium, color = Nscm.Text)
            if (subtitle != null) Text(subtitle, style = MaterialTheme.typography.bodyMedium, color = Nscm.TextDim)
        }
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically, content = trailing)
    }
}

@Composable
fun SectionLabel(text: String, modifier: Modifier = Modifier) {
    Text(text.uppercase(), modifier = modifier, style = MaterialTheme.typography.labelLarge.copy(fontSize = 12.sp, letterSpacing = 1.4.sp), color = Nscm.Cyan)
}

enum class BannerKind(val color: Color, val icon: ImageVector) {
    INFO(Nscm.Cyan, Icons.Rounded.Info),
    PENDING(Nscm.OrangeLight, Icons.Rounded.HourglassTop),
    WARNING(Nscm.Warning, Icons.Rounded.Warning),
    ERROR(Nscm.Error, Icons.Rounded.Error),
    SUCCESS(Nscm.Success, Icons.Rounded.CheckCircle),
}

@Composable
fun Banner(text: String, kind: BannerKind = BannerKind.INFO, modifier: Modifier = Modifier, action: (@Composable () -> Unit)? = null) {
    Row(
        modifier.fillMaxWidth().clip(RoundedCornerShape(14.dp)).background(kind.color.copy(alpha = 0.10f))
            .border(1.dp, kind.color.copy(alpha = 0.35f), RoundedCornerShape(14.dp)).padding(horizontal = 14.dp, vertical = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(kind.icon, null, tint = kind.color, modifier = Modifier.size(20.dp))
        Spacer(Modifier.width(10.dp))
        Text(text, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium, color = Nscm.Text)
        if (action != null) { Spacer(Modifier.width(8.dp)); action() }
    }
}

@Composable
fun StatusChip(text: String, color: Color, modifier: Modifier = Modifier) {
    Box(
        modifier.clip(RoundedCornerShape(50)).background(color.copy(alpha = 0.14f)).border(1.dp, color.copy(alpha = 0.5f), RoundedCornerShape(50))
            .padding(horizontal = 10.dp, vertical = 4.dp),
    ) {
        Text(text, color = color, style = MaterialTheme.typography.labelMedium, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
fun AvailabilityBadge(a: OptionAvailability) {
    when (a) {
        OptionAvailability.PENDING_RUNTIME -> StatusChip("Menunggu runtime", Nscm.OrangeLight)
        OptionAvailability.SUPPORTED -> StatusChip("Didukung runtime", Nscm.Success)
        OptionAvailability.UNSUPPORTED -> Row(verticalAlignment = Alignment.CenterVertically) {
            Icon(Icons.Rounded.Block, null, tint = Nscm.TextDim, modifier = Modifier.size(14.dp))
            Spacer(Modifier.width(4.dp))
            StatusChip("Tidak didukung runtime", Nscm.TextDim)
        }
    }
}

/** Tombol utama oranye bergradasi dengan animasi tekan singkat. */
@Composable
fun ChakraButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    icon: ImageVector? = null,
    enabled: Boolean = true,
    height: Dp = 56.dp,
    colors: List<Color> = listOf(Nscm.Orange, Nscm.OrangeLight),
) {
    val src = remember { MutableInteractionSource() }
    val pressed by src.collectIsPressedAsState()
    val s by animateFloatAsState(if (pressed) 0.96f else 1f, tween(120), label = "press")
    val shape = RoundedCornerShape(16.dp)
    Row(
        modifier.scale(s).heightIn(min = height).clip(shape)
            .background(if (enabled) Brush.horizontalGradient(colors) else Brush.horizontalGradient(listOf(Nscm.Outline, Nscm.Outline)))
            .clickable(interactionSource = src, indication = null, enabled = enabled, onClick = onClick)
            .padding(horizontal = 22.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.Center,
    ) {
        if (icon != null) { Icon(icon, null, tint = Color(0xFF1A0B00)); Spacer(Modifier.width(10.dp)) }
        Text(text, color = if (enabled) Color(0xFF1A0B00) else Nscm.TextDim, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.ExtraBold)
    }
}

@Composable
fun GhostButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, icon: ImageVector? = null, enabled: Boolean = true, color: Color = Nscm.Cyan) {
    OutlinedButton(
        onClick = onClick, enabled = enabled, modifier = modifier.defaultMinSize(minHeight = 48.dp),
        shape = RoundedCornerShape(14.dp), border = BorderStroke(1.dp, if (enabled) color.copy(alpha = 0.7f) else Nscm.Outline),
    ) {
        if (icon != null) { Icon(icon, null, tint = if (enabled) color else Nscm.TextDim, modifier = Modifier.size(20.dp)); Spacer(Modifier.width(8.dp)) }
        Text(text, color = if (enabled) color else Nscm.TextDim, style = MaterialTheme.typography.labelLarge, maxLines = 1)
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun <T> ChoiceChips(options: List<T>, selected: T, label: (T) -> String, enabled: Boolean = true, onSelect: (T) -> Unit) {
    FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        options.forEach { o ->
            FilterChip(
                selected = o == selected, enabled = enabled, onClick = { onSelect(o) },
                label = { Text(label(o), style = MaterialTheme.typography.labelLarge.copy(fontSize = 14.sp)) },
                modifier = Modifier.heightIn(min = 44.dp),
                colors = FilterChipDefaults.filterChipColors(
                    selectedContainerColor = Nscm.Cyan.copy(alpha = 0.22f), selectedLabelColor = Nscm.Cyan,
                    labelColor = Nscm.Text, containerColor = Nscm.Bg1.copy(alpha = 0.6f),
                ),
            )
        }
    }
}

@Composable
fun SettingBlock(title: String, availability: OptionAvailability?, modifier: Modifier = Modifier, description: String? = null, content: @Composable ColumnScope.() -> Unit) {
    NeonCard(modifier, padding = 16.dp) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(title, Modifier.weight(1f), style = MaterialTheme.typography.titleMedium, color = Nscm.Text)
            if (availability != null) AvailabilityBadge(availability)
        }
        if (description != null) Text(description, style = MaterialTheme.typography.bodySmall, color = Nscm.TextDim)
        Spacer(Modifier.size(10.dp))
        content()
    }
}

@Composable
fun LabeledSlider(value: Float, range: ClosedFloatingPointRange<Float>, steps: Int, format: (Float) -> String, enabled: Boolean = true, onChange: (Float) -> Unit, onDone: () -> Unit = {}) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Slider(
            value = value, onValueChange = onChange, valueRange = range, steps = steps, enabled = enabled, onValueChangeFinished = onDone,
            modifier = Modifier.weight(1f),
            colors = SliderDefaults.colors(thumbColor = Nscm.Orange, activeTrackColor = Nscm.Orange, inactiveTrackColor = Nscm.Outline),
        )
        Spacer(Modifier.width(12.dp))
        Text(format(value), color = Nscm.Text, style = MaterialTheme.typography.titleMedium, modifier = Modifier.width(72.dp))
    }
}

@Composable
fun ToggleRow(text: String, checked: Boolean, enabled: Boolean = true, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth().heightIn(min = 48.dp).clickable(enabled = enabled) { onChange(!checked) }, verticalAlignment = Alignment.CenterVertically) {
        Text(text, Modifier.weight(1f), color = if (enabled) Nscm.Text else Nscm.TextDim)
        Switch(checked, onChange, enabled = enabled, colors = SwitchDefaults.colors(checkedTrackColor = Nscm.Orange, checkedThumbColor = Color.White))
    }
}

@Composable
fun KeyValue(key: String, value: String, valueColor: Color = Nscm.Text) {
    Row(Modifier.fillMaxWidth().padding(vertical = 3.dp)) {
        Text(key, Modifier.width(170.dp), color = Nscm.TextDim, style = MaterialTheme.typography.bodyMedium)
        Text(value, Modifier.weight(1f), color = valueColor, style = MaterialTheme.typography.bodyMedium)
    }
}

@Composable
fun ConfirmDialog(title: String, text: String, confirm: String = "Ya", danger: Boolean = false, onConfirm: () -> Unit, onDismiss: () -> Unit) {
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = { Text(text) },
        confirmButton = { TextButton(onClick = { onConfirm(); onDismiss() }) { Text(confirm, color = if (danger) Nscm.Error else Nscm.Orange) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Batal") } },
        containerColor = Nscm.Surface2,
    )
}

@Composable
fun TextInputDialog(title: String, initial: String, confirm: String = "Simpan", onConfirm: (String) -> Unit, onDismiss: () -> Unit) {
    var value by androidx.compose.runtime.remember { androidx.compose.runtime.mutableStateOf(initial) }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = {
            androidx.compose.material3.OutlinedTextField(value, { value = it.take(40) }, singleLine = true, modifier = Modifier.fillMaxWidth())
        },
        confirmButton = { TextButton(onClick = { onConfirm(value.trim()); onDismiss() }, enabled = value.isNotBlank()) { Text(confirm, color = Nscm.Orange) } },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Batal") } },
        containerColor = Nscm.Surface2,
    )
}
