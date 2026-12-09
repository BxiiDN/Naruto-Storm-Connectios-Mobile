package com.narutostorm.cm.ui.components

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.narutostorm.cm.controls.ControlGeom
import com.narutostorm.cm.controls.ControlType
import com.narutostorm.cm.controls.DpadDir
import com.narutostorm.cm.controls.SimState
import com.narutostorm.cm.controls.TouchControl
import com.narutostorm.cm.controls.TouchLayout
import com.narutostorm.cm.ui.theme.Nscm
import kotlin.math.roundToInt

/** Skala px/dp untuk kanvas pratinjau agar proporsi sama dengan layar penuh. */
@Composable
fun previewPxPerDp(canvasWidthPx: Float): Float {
    val screenWdp = LocalConfiguration.current.screenWidthDp.toFloat().coerceAtLeast(1f)
    return canvasWidthPx / screenWdp
}

/**
 * Menggambar layout kontrol sentuh. Mode editor: kontrol dapat dipilih & digeser.
 * Mode simulasi: [sim] memberi status tekan/analog; gestur ditangani pemanggil.
 */
@Composable
fun TouchLayoutCanvas(
    layout: TouchLayout,
    modifier: Modifier = Modifier,
    selectedId: String? = null,
    editable: Boolean = false,
    sim: SimState? = null,
    fullScreenScale: Boolean = false,
    onSelect: (String?) -> Unit = {},
    onMoved: (TouchControl, Float, Float) -> Unit = { _, _, _ -> },
    overlay: @Composable (geoms: List<ControlGeom>) -> Unit = {},
) {
    BoxWithConstraints(
        modifier.clip(RoundedCornerShape(18.dp))
            .background(Brush.radialGradient(listOf(Nscm.Surface2, Nscm.Bg0)))
            .border(1.dp, Nscm.Outline, RoundedCornerShape(18.dp))
            .then(if (editable) Modifier.pointerInput(Unit) { detectTapGestures { onSelect(null) } } else Modifier),
    ) {
        val density = LocalDensity.current
        val w = constraints.maxWidth.toFloat()
        val h = constraints.maxHeight.toFloat()
        val pxPerDp = if (fullScreenScale) density.density else previewPxPerDp(w)
        var drag by remember { mutableStateOf<Pair<String, Offset>?>(null) }
        val geoms = layout.controls.map { c ->
            val d = drag
            val cc = if (d != null && d.first == c.id) c.copy(x = d.second.x, y = d.second.y) else c
            ControlGeom.of(cc, w, h, pxPerDp)
        }
        // Grid bantu tipis.
        Canvas(Modifier.fillMaxSize()) {
            val step = size.width / 16f
            var x = step
            while (x < size.width) { drawLine(Nscm.Outline.copy(alpha = 0.25f), Offset(x, 0f), Offset(x, size.height)); x += step }
            var y = step
            while (y < size.height) { drawLine(Nscm.Outline.copy(alpha = 0.25f), Offset(0f, y), Offset(size.width, y)); y += step }
        }
        geoms.forEach { g ->
            val c = g.control
            val pressed = sim?.pressedControls?.contains(c.id) == true
            val selected = c.id == selectedId
            val wDp = with(density) { (g.halfW * 2).toDp() }
            val hDp = with(density) { (g.halfH * 2).toDp() }
            Box(
                Modifier.offset { IntOffset((g.cx - g.halfW).roundToInt(), (g.cy - g.halfH).roundToInt()) }
                    .size(wDp, hDp)
                    .then(
                        if (editable) Modifier
                            .pointerInput(c.id) { detectTapGestures { onSelect(c.id) } }
                            .pointerInput(c.id, w, h) {
                                detectDragGestures(
                                    onDragStart = { onSelect(c.id); drag = c.id to Offset(c.x, c.y) },
                                    onDragEnd = { drag?.let { (_, p) -> onMoved(c, p.x, p.y) }; drag = null },
                                    onDragCancel = { drag = null },
                                ) { change, amount ->
                                    change.consume()
                                    val cur = drag?.second ?: Offset(c.x, c.y)
                                    drag = c.id to Offset((cur.x + amount.x / w).coerceIn(0f, 1f), (cur.y + amount.y / h).coerceIn(0f, 1f))
                                }
                            }
                        else Modifier
                    ),
                contentAlignment = Alignment.Center,
            ) {
                Canvas(Modifier.fillMaxSize().alpha(c.opacity)) {
                    drawControl(c, pressed, sim?.sticks?.get(c.id)?.processed?.let { Offset(it.x, it.y) }, sim?.dpad?.get(c.id))
                    if (selected) drawRoundRect(Nscm.OrangeLight, style = Stroke(3.dp.toPx()), cornerRadius = CornerRadius(12.dp.toPx()))
                }
                if (c.type != ControlType.DPAD) {
                    Text(
                        c.label, color = Color.White.copy(alpha = (c.opacity + 0.2f).coerceAtMost(1f)), textAlign = TextAlign.Center,
                        fontSize = (11f * (pxPerDp / density.density).coerceIn(0.6f, 1.4f) * c.scale.coerceIn(0.8f, 1.4f)).sp,
                        fontWeight = FontWeight.Bold, maxLines = 2, lineHeight = 12.sp,
                        modifier = if (c.type == ControlType.ANALOG_STICK) Modifier.align(Alignment.BottomCenter) else Modifier,
                    )
                }
            }
        }
        overlay(geoms)
    }
}

private fun DrawScope.drawControl(c: TouchControl, pressed: Boolean, knob: Offset?, dir: DpadDir?) {
    val accent = when (c.type) {
        ControlType.BUTTON -> Nscm.Orange
        ControlType.SHOULDER -> Nscm.Cyan
        ControlType.MENU -> Nscm.TextDim
        else -> Nscm.Cyan
    }
    val fill = if (pressed) accent.copy(alpha = 0.75f) else Color.Black.copy(alpha = 0.35f)
    when (c.type) {
        ControlType.ANALOG_STICK -> {
            val r = size.minDimension / 2
            drawCircle(Color.Black.copy(alpha = 0.3f), r)
            drawCircle(accent.copy(alpha = 0.8f), r - 2.dp.toPx(), style = Stroke(2.dp.toPx()))
            val k = knob ?: Offset.Zero
            drawCircle(Brush.radialGradient(listOf(accent, accent.copy(alpha = 0.4f))), r * 0.38f, center = center + Offset(k.x * r * 0.6f, k.y * r * 0.6f))
        }
        ControlType.DPAD -> {
            val s = size.minDimension
            val arm = s / 3
            fun arm(o: Offset, active: Boolean) = drawRoundRect(
                if (active) accent.copy(alpha = 0.85f) else Color.Black.copy(alpha = 0.35f), topLeft = o, size = Size(arm, arm),
                cornerRadius = CornerRadius(6.dp.toPx()),
            )
            val d = dir ?: DpadDir.NONE
            arm(Offset(arm, 0f), d.inputs.any { it.name == "DPAD_UP" })
            arm(Offset(arm, 2 * arm), d.inputs.any { it.name == "DPAD_DOWN" })
            arm(Offset(0f, arm), d.inputs.any { it.name == "DPAD_LEFT" })
            arm(Offset(2 * arm, arm), d.inputs.any { it.name == "DPAD_RIGHT" })
            drawRect(Color.Black.copy(alpha = 0.35f), topLeft = Offset(arm, arm), size = Size(arm, arm))
            drawRoundRect(accent.copy(alpha = 0.6f), topLeft = Offset(arm, 0f), size = Size(arm, s), cornerRadius = CornerRadius(6.dp.toPx()), style = Stroke(1.5.dp.toPx()))
            drawRoundRect(accent.copy(alpha = 0.6f), topLeft = Offset(0f, arm), size = Size(s, arm), cornerRadius = CornerRadius(6.dp.toPx()), style = Stroke(1.5.dp.toPx()))
        }
        ControlType.BUTTON -> {
            drawCircle(fill)
            drawCircle(accent, style = Stroke(2.5.dp.toPx()), radius = size.minDimension / 2 - 1.5.dp.toPx())
        }
        ControlType.SHOULDER, ControlType.MENU -> {
            val cr = CornerRadius(size.height / 2)
            drawRoundRect(fill, cornerRadius = cr)
            drawRoundRect(accent, cornerRadius = cr, style = Stroke(2.dp.toPx()))
        }
    }
}
