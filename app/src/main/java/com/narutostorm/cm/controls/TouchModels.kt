package com.narutostorm.cm.controls

import kotlinx.serialization.Serializable

enum class ControlType(val label: String) {
    ANALOG_STICK("Stik analog"),
    DPAD("D-pad"),
    BUTTON("Tombol aksi"),
    SHOULDER("Shoulder/trigger"),
    MENU("Tombol menu"),
}

/** Input gamepad virtual yang diteruskan ke runtime nanti. */
enum class VirtualInput(val short: String) {
    A("A"), B("B"), X("X"), Y("Y"),
    LB("LB"), RB("RB"), LT("LT"), RT("RT"),
    START("Start"), SELECT("Select"), L3("L3"), R3("R3"),
    DPAD_UP("↑"), DPAD_DOWN("↓"), DPAD_LEFT("←"), DPAD_RIGHT("→"),
    LEFT_STICK("L-Stick"), RIGHT_STICK("R-Stick"), DPAD("D-pad");

    companion object {
        val buttons = listOf(A, B, X, Y, LB, RB, LT, RT, START, SELECT, L3, R3)
        val forType: Map<ControlType, List<VirtualInput>> = mapOf(
            ControlType.ANALOG_STICK to listOf(LEFT_STICK, RIGHT_STICK),
            ControlType.DPAD to listOf(DPAD),
            ControlType.BUTTON to listOf(A, B, X, Y, L3, R3, LB, RB, LT, RT),
            ControlType.SHOULDER to listOf(LB, RB, LT, RT),
            ControlType.MENU to listOf(START, SELECT),
        )
    }
}

@Serializable
data class TouchControl(
    val id: String,
    val type: ControlType,
    val input: VirtualInput,
    val label: String,
    /** Posisi pusat, pecahan lebar/tinggi area (0..1). */
    val x: Float,
    val y: Float,
    /** Skala ukuran (1.0 = ukuran dasar tipe). */
    val scale: Float = 1f,
    val opacity: Float = 0.75f,
    /** Untuk analog: deadzone radial (0..0.5). */
    val deadzone: Float = 0.12f,
    /** Untuk analog: pengali sensitivitas (0.5..2.0). */
    val sensitivity: Float = 1f,
) {
    fun clamped(): TouchControl = copy(
        x = x.coerceIn(0f, 1f), y = y.coerceIn(0f, 1f),
        scale = scale.coerceIn(0.5f, 2.5f), opacity = opacity.coerceIn(0.1f, 1f),
        deadzone = deadzone.coerceIn(0f, 0.5f), sensitivity = sensitivity.coerceIn(0.5f, 2f),
        label = label.take(16),
    )

    /** Ukuran dasar dalam dp sebelum skala. */
    val baseSizeDp: Float
        get() = when (type) {
            ControlType.ANALOG_STICK -> 150f
            ControlType.DPAD -> 130f
            ControlType.BUTTON -> 68f
            ControlType.SHOULDER -> 64f
            ControlType.MENU -> 48f
        }
}

@Serializable
data class TouchLayout(
    val id: String,
    val name: String,
    val controls: List<TouchControl>,
    /** false = pemetaan belum diverifikasi dengan runtime game. */
    val verified: Boolean = false,
    val note: String = "",
    val builtIn: Boolean = false,
)

@Serializable
data class ControlsConfig(
    val layouts: List<TouchLayout>,
    val activeLayoutId: String,
)

/** Format file ekspor/impor layout. */
@Serializable
data class LayoutExport(
    val format: String = FORMAT,
    val version: Int = 1,
    val layout: TouchLayout,
) {
    companion object { const val FORMAT = "nscm-touch-layout" }
}
