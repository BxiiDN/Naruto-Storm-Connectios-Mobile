package com.narutostorm.cm.graphics

import com.narutostorm.cm.runtime.CapabilityGate
import com.narutostorm.cm.runtime.OptionAvailability
import com.narutostorm.cm.runtime.RuntimeCapability
import com.narutostorm.cm.runtime.RuntimeInfo
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GraphicsTest {
    @Test fun presetsDetectThemselves() {
        GraphicsPresets.all.forEach { (p, s) -> assertEquals(p, s.detectPreset()) }
        assertEquals(GraphicsPreset.CUSTOM, GraphicsPresets.balanced.copy(fpsLimit = 90).detectPreset())
        // Preset ditentukan oleh nilai, bukan label yang tersimpan.
        assertEquals(GraphicsPreset.SAVER, GraphicsPresets.saver.copy(preset = GraphicsPreset.CUSTOM).detectPreset())
    }

    @Test fun normalizeClampsBadValues() {
        val n = GraphicsSettings(renderScale = 3f, fpsLimit = 37, anisotropic = 3).normalized()
        assertEquals(1f, n.renderScale, 0f)
        assertEquals(60, n.fpsLimit)
        assertEquals(4, n.anisotropic)
    }

    @Test fun resolutionWidths() {
        assertEquals(2880, InternalResolution.NATIVE.widthFor(AspectMode.R16_10))
        assertEquals(1920, InternalResolution.P1080.widthFor(AspectMode.R16_9))
        assertEquals(1280, InternalResolution.P720.widthFor(AspectMode.R16_9))
    }

    @Test fun capabilityGate() {
        assertEquals(OptionAvailability.PENDING_RUNTIME, CapabilityGate.availability(null, RuntimeCapability.VSYNC))
        val rt = RuntimeInfo("x", "X", "1", 1, setOf(RuntimeCapability.VSYNC))
        assertEquals(OptionAvailability.SUPPORTED, CapabilityGate.availability(rt, RuntimeCapability.VSYNC))
        assertEquals(OptionAvailability.UNSUPPORTED, CapabilityGate.availability(rt, RuntimeCapability.MOTION_BLUR))
        assertFalse(CapabilityGate.isEditable(OptionAvailability.UNSUPPORTED))
        assertTrue(CapabilityGate.isEditable(OptionAvailability.PENDING_RUNTIME))
    }
}
