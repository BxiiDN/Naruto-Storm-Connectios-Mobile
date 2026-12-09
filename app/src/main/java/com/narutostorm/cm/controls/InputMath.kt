package com.narutostorm.cm.controls

import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.hypot
import kotlin.math.min

data class Vec2(val x: Float, val y: Float) {
    val length: Float get() = hypot(x, y)
    companion object { val ZERO = Vec2(0f, 0f) }
}

enum class DpadDir(val inputs: Set<VirtualInput>) {
    NONE(emptySet()),
    UP(setOf(VirtualInput.DPAD_UP)), DOWN(setOf(VirtualInput.DPAD_DOWN)),
    LEFT(setOf(VirtualInput.DPAD_LEFT)), RIGHT(setOf(VirtualInput.DPAD_RIGHT)),
    UP_LEFT(setOf(VirtualInput.DPAD_UP, VirtualInput.DPAD_LEFT)), UP_RIGHT(setOf(VirtualInput.DPAD_UP, VirtualInput.DPAD_RIGHT)),
    DOWN_LEFT(setOf(VirtualInput.DPAD_DOWN, VirtualInput.DPAD_LEFT)), DOWN_RIGHT(setOf(VirtualInput.DPAD_DOWN, VirtualInput.DPAD_RIGHT)),
}

/** Matematika input murni (diuji unit). Koordinat layar: y ke bawah positif. */
object InputMath {
    /** Vektor mentah dari sentuhan relatif pusat, dinormalisasi oleh radius dan dibatasi panjang 1. */
    fun rawStick(dx: Float, dy: Float, radius: Float): Vec2 {
        if (radius <= 0f) return Vec2.ZERO
        val nx = dx / radius
        val ny = dy / radius
        val len = hypot(nx, ny)
        return if (len > 1f) Vec2(nx / len, ny / len) else Vec2(nx, ny)
    }

    /**
     * Deadzone radial berskala: di bawah deadzone = 0, di atasnya dipetakan ulang ke 0..1
     * agar tidak ada lompatan nilai. Lalu dikali sensitivitas dan dibatasi 1.
     */
    fun applyDeadzone(raw: Vec2, deadzone: Float, sensitivity: Float): Vec2 {
        val len = raw.length
        val dz = deadzone.coerceIn(0f, 0.95f)
        if (len <= dz || len == 0f) return Vec2.ZERO
        val scaled = ((len - dz) / (1f - dz)) * sensitivity
        val out = min(scaled, 1f)
        return Vec2(raw.x / len * out, raw.y / len * out)
    }

    /** Arah D-pad 8 arah dengan zona mati tengah. */
    fun dpad(dx: Float, dy: Float, radius: Float, centerDead: Float = 0.25f): DpadDir {
        if (radius <= 0f || hypot(dx, dy) < radius * centerDead) return DpadDir.NONE
        val deg = Math.toDegrees(atan2(-dy.toDouble(), dx.toDouble())).let { if (it < 0) it + 360 else it }
        val sector = (((deg + 22.5) % 360) / 45).toInt()
        return when (sector) {
            0 -> DpadDir.RIGHT
            1 -> DpadDir.UP_RIGHT
            2 -> DpadDir.UP
            3 -> DpadDir.UP_LEFT
            4 -> DpadDir.LEFT
            5 -> DpadDir.DOWN_LEFT
            6 -> DpadDir.DOWN
            else -> DpadDir.DOWN_RIGHT
        }
    }

    fun hit(px: Float, py: Float, cx: Float, cy: Float, radius: Float): Boolean = hypot(px - cx, py - cy) <= radius

    /** Label kombinasi yang stabil, mis. "RB + A". */
    fun comboLabel(pressed: Collection<VirtualInput>): String =
        pressed.sortedBy { it.ordinal }.joinToString(" + ") { it.short }

    fun approxEq(a: Float, b: Float, eps: Float = 1e-4f) = abs(a - b) <= eps
}
