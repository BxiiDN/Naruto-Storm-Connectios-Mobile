package com.narutostorm.cm.gamepad

import android.view.KeyEvent
import com.narutostorm.cm.controls.VirtualInput
import kotlinx.serialization.Serializable

enum class ConnectionKind(val label: String) {
    USB("USB"),
    BLUETOOTH("Bluetooth"),
    EXTERNAL_UNKNOWN("Eksternal (jenis koneksi tidak diketahui)"),
    BUILT_IN("Bawaan perangkat"),
}

data class GamepadInfo(
    val deviceId: Int,
    val name: String,
    val descriptor: String,
    val vendorId: Int,
    val productId: Int,
    val connection: ConnectionKind,
    val connected: Boolean,
    val hasVibrator: Boolean,
    val axes: List<Int>,
    val supportedButtons: List<Int>,
    val lastSeen: Long,
) {
    val vidPid: String get() = String.format("%04X:%04X", vendorId, productId)
}

/** Status input langsung untuk halaman tes. */
data class LiveInput(
    val pressedKeys: Set<Int> = emptySet(),
    val axes: Map<Int, Float> = emptyMap(),
    val lastKey: String? = null,
    val eventCount: Long = 0,
)

/** Profil remapping per controller (kunci: InputDevice.descriptor). */
@Serializable
data class ControllerProfile(
    val descriptor: String,
    val name: String,
    /** keycode fisik -> input virtual. */
    val keyMap: Map<Int, VirtualInput> = DEFAULT_KEYMAP,
    val stickDeadzone: Float = 0.10f,
    val triggerDeadzone: Float = 0.05f,
    val invertRightY: Boolean = false,
) {
    fun inputFor(keyCode: Int): VirtualInput? = keyMap[keyCode]
    fun keyFor(input: VirtualInput): Int? = keyMap.entries.firstOrNull { it.value == input }?.key

    /** Menetapkan [keyCode] ke [input]; pemetaan lama untuk input itu dan untuk keycode itu dihapus. */
    fun remap(input: VirtualInput, keyCode: Int): ControllerProfile =
        copy(keyMap = keyMap.filterNot { it.value == input || it.key == keyCode } + (keyCode to input))

    companion object {
        val DEFAULT_KEYMAP: Map<Int, VirtualInput> = mapOf(
            KeyEvent.KEYCODE_BUTTON_A to VirtualInput.A,
            KeyEvent.KEYCODE_BUTTON_B to VirtualInput.B,
            KeyEvent.KEYCODE_BUTTON_X to VirtualInput.X,
            KeyEvent.KEYCODE_BUTTON_Y to VirtualInput.Y,
            KeyEvent.KEYCODE_BUTTON_L1 to VirtualInput.LB,
            KeyEvent.KEYCODE_BUTTON_R1 to VirtualInput.RB,
            KeyEvent.KEYCODE_BUTTON_L2 to VirtualInput.LT,
            KeyEvent.KEYCODE_BUTTON_R2 to VirtualInput.RT,
            KeyEvent.KEYCODE_BUTTON_START to VirtualInput.START,
            KeyEvent.KEYCODE_BUTTON_SELECT to VirtualInput.SELECT,
            KeyEvent.KEYCODE_BUTTON_THUMBL to VirtualInput.L3,
            KeyEvent.KEYCODE_BUTTON_THUMBR to VirtualInput.R3,
            KeyEvent.KEYCODE_DPAD_UP to VirtualInput.DPAD_UP,
            KeyEvent.KEYCODE_DPAD_DOWN to VirtualInput.DPAD_DOWN,
            KeyEvent.KEYCODE_DPAD_LEFT to VirtualInput.DPAD_LEFT,
            KeyEvent.KEYCODE_DPAD_RIGHT to VirtualInput.DPAD_RIGHT,
        )

        val REMAPPABLE: List<VirtualInput> = listOf(
            VirtualInput.A, VirtualInput.B, VirtualInput.X, VirtualInput.Y,
            VirtualInput.LB, VirtualInput.RB, VirtualInput.LT, VirtualInput.RT,
            VirtualInput.START, VirtualInput.SELECT, VirtualInput.L3, VirtualInput.R3,
            VirtualInput.DPAD_UP, VirtualInput.DPAD_DOWN, VirtualInput.DPAD_LEFT, VirtualInput.DPAD_RIGHT,
        )
    }
}

@Serializable
data class GamepadConfig(val profiles: List<ControllerProfile> = emptyList())
