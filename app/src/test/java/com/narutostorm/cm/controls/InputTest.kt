package com.narutostorm.cm.controls

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class InputTest {
    private fun eq(e: Float, a: Float) = assertEquals(e, a, 1e-4f)

    @Test fun stickClampsToUnitCircle() {
        val v = InputMath.rawStick(300f, 400f, 100f)
        eq(1f, v.length); eq(0.6f, v.x); eq(0.8f, v.y)
        eq(0.5f, InputMath.rawStick(50f, 0f, 100f).x)
        assertEquals(Vec2.ZERO, InputMath.rawStick(1f, 1f, 0f))
    }

    @Test fun deadzoneRescalesWithoutJump() {
        assertEquals(Vec2.ZERO, InputMath.applyDeadzone(Vec2(0.1f, 0f), 0.12f, 1f))
        eq(0f, InputMath.applyDeadzone(Vec2(0.1201f, 0f), 0.12f, 1f).x.let { if (it < 1e-3f) 0f else it })
        eq(1f, InputMath.applyDeadzone(Vec2(1f, 0f), 0.12f, 1f).x)
        eq(0.5f, InputMath.applyDeadzone(Vec2(0.56f, 0f), 0.12f, 1f).x)
        eq(1f, InputMath.applyDeadzone(Vec2(0.6f, 0f), 0.2f, 2f).x) // sensitivitas dibatasi 1
    }

    @Test fun dpadEightDirections() {
        assertEquals(DpadDir.NONE, InputMath.dpad(2f, 2f, 100f))
        assertEquals(DpadDir.RIGHT, InputMath.dpad(80f, 0f, 100f))
        assertEquals(DpadDir.UP, InputMath.dpad(0f, -80f, 100f)) // y layar ke bawah
        assertEquals(DpadDir.DOWN_LEFT, InputMath.dpad(-60f, 60f, 100f))
        assertEquals(DpadDir.UP_RIGHT, InputMath.dpad(60f, -60f, 100f))
        assertEquals(DpadDir.LEFT, InputMath.dpad(-90f, 10f, 100f))
    }

    @Test fun comboLabelIsStable() {
        assertEquals("A + RB", InputMath.comboLabel(listOf(VirtualInput.RB, VirtualInput.A)))
    }

    private val stick = TouchControl("ls", ControlType.ANALOG_STICK, VirtualInput.LEFT_STICK, "Gerak", 0.2f, 0.7f)
    private val btnA = TouchControl("a", ControlType.BUTTON, VirtualInput.A, "A", 0.8f, 0.7f)
    private val btnB = TouchControl("b", ControlType.BUTTON, VirtualInput.B, "B", 0.88f, 0.7f)
    private val dpad = TouchControl("dp", ControlType.DPAD, VirtualInput.DPAD, "D", 0.2f, 0.25f)
    private val lb = TouchControl("lb", ControlType.SHOULDER, VirtualInput.LB, "LB", 0.5f, 0.1f)
    private fun sim() = TouchSimulator(listOf(stick, btnA, btnB, dpad, lb).map { ControlGeom.of(it, 1000f, 600f, 1f) })

    @Test fun geometry() {
        val g = ControlGeom.of(stick, 1000f, 600f, 1f)
        eq(200f, g.cx); eq(420f, g.cy); eq(75f, g.radius)
        val s = ControlGeom.of(lb, 1000f, 600f, 1f)
        eq(51.2f, s.halfW); eq(24f, s.halfH)
        assertTrue(s.contains(545f, 70f)) // persegi panjang, bukan lingkaran
    }

    @Test fun multitouchStickAndButton() {
        val s = sim()
        s.down(1, 200f, 420f)
        s.move(1, 275f, 420f)
        s.down(2, 800f, 420f)
        val st = s.state()
        assertEquals(2, st.pointers)
        eq(1f, st.sticks.getValue("ls").processed.x)
        assertTrue(VirtualInput.LEFT_STICK in st.pressedInputs)
        assertTrue(VirtualInput.A in st.pressedInputs)
        s.up(1)
        val st2 = s.state()
        assertFalse("ls" in st2.sticks)
        assertEquals(setOf(VirtualInput.A), st2.pressedInputs)
    }

    @Test fun stickKeepsOwnershipOutsideItsArea() {
        val s = sim()
        s.down(1, 200f, 420f)
        s.move(1, 600f, 420f) // jauh di luar stik
        val st = s.state()
        eq(1f, st.sticks.getValue("ls").processed.x)
        assertTrue(st.pressedControls == setOf("ls"))
    }

    @Test fun slidingBetweenButtons() {
        val s = sim()
        s.down(1, 800f, 420f)
        assertEquals(setOf(VirtualInput.A), s.state().pressedInputs)
        s.move(1, 880f, 420f)
        assertEquals(setOf(VirtualInput.B), s.state().pressedInputs)
    }

    @Test fun dpadDiagonalAndCombo() {
        val s = sim()
        s.down(1, 200f, 150f)
        s.move(1, 250f, 100f)
        s.down(2, 500f, 60f)
        val st = s.state()
        assertEquals(DpadDir.UP_RIGHT, st.dpad["dp"])
        assertTrue(st.pressedInputs.containsAll(listOf(VirtualInput.DPAD_UP, VirtualInput.DPAD_RIGHT, VirtualInput.LB)))
        s.reset()
        assertEquals(0, s.state().pointers)
    }

    @Test fun layoutExportRoundTrip() {
        val l = DefaultLayouts.storm()
        val imported = ControlsRepository.parseImport(ControlsRepository.exportOf(l))
        assertNotEquals(l.id, imported.id)
        assertFalse(imported.builtIn)
        assertFalse(imported.verified)
        assertEquals(l.controls.size, imported.controls.size)
        assertTrue(imported.name.endsWith("(impor)"))
    }

    @Test fun layoutImportValidation() {
        fun fails(t: String) = assertTrue(runCatching { ControlsRepository.parseImport(t) }.exceptionOrNull() is IllegalArgumentException)
        fails("bukan json")
        fails(ControlsRepository.exportOf(DefaultLayouts.storm()).replace("nscm-touch-layout", "lain"))
        fails(ControlsRepository.exportOf(DefaultLayouts.storm().copy(controls = emptyList())))
        val dup = DefaultLayouts.storm().let { it.copy(controls = it.controls + it.controls.first()) }
        fails(ControlsRepository.exportOf(dup))
        // Nilai di luar batas dijepit.
        val wild = DefaultLayouts.storm().let { it.copy(controls = it.controls.map { c -> c.copy(x = 5f, scale = 99f, opacity = 0f) }) }
        val ok = ControlsRepository.parseImport(ControlsRepository.exportOf(wild))
        assertTrue(ok.controls.all { it.x == 1f && it.scale == 2.5f && it.opacity == 0.1f })
    }

    @Test fun stormLayoutIsMarkedUnverified() {
        val l = DefaultLayouts.storm()
        assertFalse(l.verified)
        assertEquals(l.controls.size, l.controls.map { it.id }.toSet().size)
    }
}
