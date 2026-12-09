package com.narutostorm.cm.controls

/**
 * Layout awal untuk arena fighting Storm Connections.
 * Label aksi adalah PEMETAAN AWAL yang PERLU DIVERIFIKASI saat runtime tersedia;
 * yang pasti dikirim hanyalah input gamepad virtual (A/B/X/Y/LB/...).
 */
object DefaultLayouts {
    const val STORM_ID = "storm-connections-default"
    const val COMPACT_ID = "storm-compact"

    fun storm(): TouchLayout = TouchLayout(
        id = STORM_ID,
        name = "Storm Connections (awal)",
        builtIn = true,
        verified = false,
        note = "Pemetaan aksi awal berdasarkan tata letak gamepad umum game arena. Verifikasi saat runtime tersedia.",
        controls = listOf(
            TouchControl("move", ControlType.ANALOG_STICK, VirtualInput.LEFT_STICK, "Gerak", 0.13f, 0.68f, 1.05f, 0.7f),
            TouchControl("dpad", ControlType.DPAD, VirtualInput.DPAD, "Item", 0.30f, 0.86f, 0.75f, 0.6f),
            TouchControl("btn_a", ControlType.BUTTON, VirtualInput.A, "Lompat", 0.86f, 0.80f, 1.1f),
            TouchControl("btn_b", ControlType.BUTTON, VirtualInput.B, "Serang", 0.93f, 0.64f, 1.2f),
            TouchControl("btn_x", ControlType.BUTTON, VirtualInput.X, "Ninja Tool", 0.78f, 0.64f, 1.0f),
            TouchControl("btn_y", ControlType.BUTTON, VirtualInput.Y, "Chakra", 0.86f, 0.48f, 1.0f),
            TouchControl("lb", ControlType.SHOULDER, VirtualInput.LB, "Support 1", 0.70f, 0.38f, 1.0f, 0.65f),
            TouchControl("rb", ControlType.SHOULDER, VirtualInput.RB, "Support 2", 0.92f, 0.38f, 1.0f, 0.65f),
            TouchControl("lt", ControlType.SHOULDER, VirtualInput.LT, "Item", 0.70f, 0.24f, 0.9f, 0.6f),
            TouchControl("rt", ControlType.SHOULDER, VirtualInput.RT, "Guard", 0.92f, 0.24f, 1.0f, 0.65f),
            TouchControl("start", ControlType.MENU, VirtualInput.START, "Pause", 0.54f, 0.07f, 1.0f, 0.6f),
            TouchControl("select", ControlType.MENU, VirtualInput.SELECT, "Menu", 0.46f, 0.07f, 1.0f, 0.6f),
        ),
    )

    fun compact(): TouchLayout = storm().let { base ->
        base.copy(
            id = COMPACT_ID,
            name = "Ringkas (jari besar)",
            note = "Variasi dengan tombol lebih besar dan transparan. Pemetaan sama dengan profil awal; perlu verifikasi.",
            controls = base.controls.map {
                when (it.type) {
                    ControlType.BUTTON -> it.copy(scale = it.scale * 1.15f, opacity = 0.55f)
                    ControlType.ANALOG_STICK -> it.copy(scale = 1.2f, opacity = 0.5f, x = 0.14f, y = 0.66f)
                    else -> it.copy(opacity = 0.5f)
                }
            },
        )
    }

    fun defaults(): List<TouchLayout> = listOf(storm(), compact())
}
