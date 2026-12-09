package com.narutostorm.cm.controls

import kotlin.math.abs

/** Geometri kontrol dalam piksel kanvas. */
data class ControlGeom(val control: TouchControl, val cx: Float, val cy: Float, val halfW: Float, val halfH: Float) {
    val radius: Float get() = minOf(halfW, halfH)
    val isRound: Boolean get() = control.type in setOf(ControlType.ANALOG_STICK, ControlType.BUTTON, ControlType.DPAD)

    fun contains(x: Float, y: Float): Boolean =
        if (isRound) InputMath.hit(x, y, cx, cy, radius) else abs(x - cx) <= halfW && abs(y - cy) <= halfH

    companion object {
        /** [pxPerDp] sudah termasuk skala pratinjau (kanvas vs layar penuh). */
        fun of(c: TouchControl, width: Float, height: Float, pxPerDp: Float): ControlGeom {
            val size = c.baseSizeDp * c.scale * pxPerDp
            val (w, h) = when (c.type) {
                ControlType.SHOULDER -> size * 1.6f to size * 0.75f
                ControlType.MENU -> size * 1.5f to size * 0.75f
                else -> size to size
            }
            return ControlGeom(c, c.x * width, c.y * height, w / 2f, h / 2f)
        }
    }
}

data class StickState(val raw: Vec2, val processed: Vec2)

data class SimState(
    val pointers: Int = 0,
    val pressedInputs: Set<VirtualInput> = emptySet(),
    val pressedControls: Set<String> = emptySet(),
    val sticks: Map<String, StickState> = emptyMap(),
    val dpad: Map<String, DpadDir> = emptyMap(),
)

/**
 * Simulator input sentuh multitouch (tanpa game). Pointer yang mulai di stik/D-pad
 * "memiliki" kontrol itu sampai dilepas; tombol aktif selama ada pointer bebas di atasnya
 * (bisa digeser antar tombol).
 */
class TouchSimulator(private var geoms: List<ControlGeom>) {
    private val positions = LinkedHashMap<Long, Pair<Float, Float>>()
    private val owners = HashMap<Long, String>()

    fun setGeometry(g: List<ControlGeom>) {
        geoms = g
        owners.entries.removeIf { e -> g.none { it.control.id == e.value } }
    }

    fun down(id: Long, x: Float, y: Float) {
        positions[id] = x to y
        // Kontrol terkecil di atas (terakhir digambar) diutamakan.
        val owner = geoms.lastOrNull { (it.control.type == ControlType.ANALOG_STICK || it.control.type == ControlType.DPAD) && it.contains(x, y) }
        if (owner != null && owners.values.none { it == owner.control.id }) owners[id] = owner.control.id
    }

    fun move(id: Long, x: Float, y: Float) {
        if (id in positions) positions[id] = x to y else down(id, x, y)
    }

    fun up(id: Long) {
        positions.remove(id)
        owners.remove(id)
    }

    fun reset() {
        positions.clear()
        owners.clear()
    }

    fun state(): SimState {
        val pressedInputs = LinkedHashSet<VirtualInput>()
        val pressedControls = LinkedHashSet<String>()
        val sticks = HashMap<String, StickState>()
        val dpads = HashMap<String, DpadDir>()
        for ((pid, ctlId) in owners) {
            val g = geoms.firstOrNull { it.control.id == ctlId } ?: continue
            val (x, y) = positions[pid] ?: continue
            when (g.control.type) {
                ControlType.ANALOG_STICK -> {
                    val raw = InputMath.rawStick(x - g.cx, y - g.cy, g.radius)
                    val p = InputMath.applyDeadzone(raw, g.control.deadzone, g.control.sensitivity)
                    sticks[ctlId] = StickState(raw, p)
                    if (p.length > 0f) { pressedControls += ctlId; pressedInputs += g.control.input }
                }
                ControlType.DPAD -> {
                    val d = InputMath.dpad(x - g.cx, y - g.cy, g.radius)
                    dpads[ctlId] = d
                    if (d != DpadDir.NONE) { pressedControls += ctlId; pressedInputs += d.inputs }
                }
                else -> Unit
            }
        }
        val free = positions.filterKeys { it !in owners }.values
        for (g in geoms) {
            if (g.control.type == ControlType.ANALOG_STICK || g.control.type == ControlType.DPAD) continue
            if (free.any { (x, y) -> g.contains(x, y) }) {
                pressedControls += g.control.id
                pressedInputs += g.control.input
            }
        }
        return SimState(positions.size, pressedInputs, pressedControls, sticks, dpads)
    }
}
