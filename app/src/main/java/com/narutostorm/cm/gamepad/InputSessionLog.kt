package com.narutostorm.cm.gamepad

import com.narutostorm.cm.controls.VirtualInput
import kotlinx.serialization.Serializable
import kotlin.math.abs

/** Ringkasan hasil tes input (gamepad + simulasi sentuh) untuk ekspor diagnostik. */
@Serializable
data class InputTestSummary(
    val startedAt: Long,
    val gamepads: List<GamepadSeen>,
    val gamepadKeys: Map<String, List<String>>,
    val gamepadAxesMoved: Map<String, List<String>>,
    val unmappedKeys: Map<String, List<String>>,
    val touchMaxPointers: Int,
    val touchInputsPressed: List<String>,
    val touchCombos: List<String>,
    val touchStickMaxMagnitude: Float,
)

@Serializable
data class GamepadSeen(val name: String, val vidPid: String, val connection: String, val axes: Int, val buttons: Int)

class InputSessionLog {
    private val started = System.currentTimeMillis()
    private val devices = LinkedHashMap<String, GamepadSeen>()
    private val keys = LinkedHashMap<String, LinkedHashSet<String>>()
    private val unmapped = LinkedHashMap<String, LinkedHashSet<String>>()
    private val axes = LinkedHashMap<String, LinkedHashSet<String>>()
    private var maxPointers = 0
    private val touchPressed = LinkedHashSet<String>()
    private val combos = LinkedHashSet<String>()
    private var stickMax = 0f

    @Synchronized fun deviceSeen(d: GamepadInfo) {
        devices[d.descriptor] = GamepadSeen(d.name, d.vidPid, d.connection.label, d.axes.size, d.supportedButtons.size)
    }

    @Synchronized fun keyPressed(device: String, key: String, mapped: VirtualInput?) {
        keys.getOrPut(device) { LinkedHashSet() } += key
        if (mapped == null) unmapped.getOrPut(device) { LinkedHashSet() } += key
    }

    @Synchronized fun axisMoved(device: String, values: Map<Int, Float>) {
        val set = axes.getOrPut(device) { LinkedHashSet() }
        values.forEach { (a, v) -> if (abs(v) > 0.5f) set += android.view.MotionEvent.axisToString(a) }
    }

    @Synchronized fun touch(pointers: Int, pressed: Set<VirtualInput>, combo: String?, stickMagnitude: Float) {
        maxPointers = maxOf(maxPointers, pointers)
        pressed.forEach { touchPressed += it.short }
        if (combo != null && combos.size < 200) combos += combo
        stickMax = maxOf(stickMax, stickMagnitude)
    }

    @Synchronized fun summary() = InputTestSummary(
        startedAt = started,
        gamepads = devices.values.toList(),
        gamepadKeys = keys.mapValues { it.value.toList() },
        gamepadAxesMoved = axes.mapValues { it.value.toList() },
        unmappedKeys = unmapped.mapValues { it.value.toList() },
        touchMaxPointers = maxPointers,
        touchInputsPressed = touchPressed.toList(),
        touchCombos = combos.toList(),
        touchStickMaxMagnitude = stickMax,
    )
}
