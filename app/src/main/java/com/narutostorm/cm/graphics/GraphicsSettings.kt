package com.narutostorm.cm.graphics

import com.narutostorm.cm.runtime.RuntimeCapability
import kotlinx.serialization.Serializable

enum class GraphicsPreset(val label: String) { SAVER("Hemat"), BALANCED("Seimbang"), QUALITY("Kualitas"), CUSTOM("Kustom") }
enum class AspectMode(val label: String) { ORIGINAL("Asli"), R16_9("16:9"), R16_10("16:10") }
enum class FramePacing(val label: String) { OFF("Mati"), AUTO("Otomatis"), STRICT("Ketat") }
enum class Quality3(val label: String) { LOW("Rendah"), MEDIUM("Sedang"), HIGH("Tinggi") }
enum class ShadowQuality(val label: String) { OFF("Mati"), LOW("Rendah"), MEDIUM("Sedang"), HIGH("Tinggi") }
enum class AntiAliasing(val label: String) { OFF("Mati"), FXAA("FXAA"), MSAA2X("MSAA 2x"), MSAA4X("MSAA 4x") }

/** Tinggi resolusi internal; lebar mengikuti rasio yang dipilih. Layar Pad 6: 2880×1800 (16:10). */
enum class InternalResolution(val height: Int, val label: String) {
    P720(720, "720p"),
    P800(800, "800p"),
    P900(900, "900p"),
    P1080(1080, "1080p"),
    P1200(1200, "1200p"),
    P1600(1600, "1600p"),
    NATIVE(1800, "Native 1800p");

    fun widthFor(aspect: AspectMode): Int = when (aspect) {
        AspectMode.R16_9 -> (height * 16 + 8) / 9
        AspectMode.R16_10, AspectMode.ORIGINAL -> height * 16 / 10
    }
}

@Serializable
data class GraphicsSettings(
    val preset: GraphicsPreset = GraphicsPreset.BALANCED,
    val internalResolution: InternalResolution = InternalResolution.P1200,
    val renderScale: Float = 0.85f,
    val aspect: AspectMode = AspectMode.ORIGINAL,
    val fpsLimit: Int = 60,
    val vsync: Boolean = true,
    val framePacing: FramePacing = FramePacing.AUTO,
    val textureQuality: Quality3 = Quality3.MEDIUM,
    val antiAliasing: AntiAliasing = AntiAliasing.FXAA,
    val anisotropic: Int = 4,
    val shadows: ShadowQuality = ShadowQuality.MEDIUM,
    val bloom: Boolean = true,
    val motionBlur: Boolean = false,
    val effects: Quality3 = Quality3.MEDIUM,
) {
    fun withoutPreset(): GraphicsSettings = copy(preset = GraphicsPreset.CUSTOM)

    /** Preset yang cocok persis dengan nilai sekarang, atau CUSTOM. */
    fun detectPreset(): GraphicsPreset =
        GraphicsPresets.all.entries.firstOrNull { (_, v) -> v.copy(preset = preset) == this }?.key ?: GraphicsPreset.CUSTOM

    fun normalized(): GraphicsSettings = copy(
        renderScale = renderScale.coerceIn(0.5f, 1.0f),
        fpsLimit = if (fpsLimit in FPS_OPTIONS) fpsLimit else 60,
        anisotropic = if (anisotropic in ANISO_OPTIONS) anisotropic else 4,
    )

    companion object {
        val FPS_OPTIONS = listOf(30, 45, 60, 90, 120)
        val ANISO_OPTIONS = listOf(1, 2, 4, 8, 16)
    }
}

object GraphicsPresets {
    val saver = GraphicsSettings(
        preset = GraphicsPreset.SAVER, internalResolution = InternalResolution.P900, renderScale = 0.75f,
        fpsLimit = 30, vsync = true, framePacing = FramePacing.AUTO, textureQuality = Quality3.LOW,
        antiAliasing = AntiAliasing.OFF, anisotropic = 2, shadows = ShadowQuality.LOW, bloom = false,
        motionBlur = false, effects = Quality3.LOW,
    )
    val balanced = GraphicsSettings(preset = GraphicsPreset.BALANCED)
    val quality = GraphicsSettings(
        preset = GraphicsPreset.QUALITY, internalResolution = InternalResolution.P1600, renderScale = 1.0f,
        fpsLimit = 60, vsync = true, framePacing = FramePacing.AUTO, textureQuality = Quality3.HIGH,
        antiAliasing = AntiAliasing.MSAA2X, anisotropic = 16, shadows = ShadowQuality.HIGH, bloom = true,
        motionBlur = true, effects = Quality3.HIGH,
    )
    val all: Map<GraphicsPreset, GraphicsSettings> = mapOf(
        GraphicsPreset.SAVER to saver, GraphicsPreset.BALANCED to balanced, GraphicsPreset.QUALITY to quality,
    )

    fun forPreset(p: GraphicsPreset, current: GraphicsSettings): GraphicsSettings = all[p] ?: current.copy(preset = GraphicsPreset.CUSTOM)
}

/** Kemampuan runtime yang dibutuhkan setiap opsi grafis. */
object GraphicsCapabilityMap {
    val internalResolution = RuntimeCapability.INTERNAL_RESOLUTION
    val renderScale = RuntimeCapability.RENDER_SCALE
    val aspect = RuntimeCapability.ASPECT_RATIO
    val fps = RuntimeCapability.FPS_LIMIT
    val vsync = RuntimeCapability.VSYNC
    val pacing = RuntimeCapability.FRAME_PACING
    val texture = RuntimeCapability.TEXTURE_QUALITY
    val aa = RuntimeCapability.ANTI_ALIASING
    val aniso = RuntimeCapability.ANISOTROPIC_FILTERING
    val shadows = RuntimeCapability.SHADOWS
    val bloom = RuntimeCapability.BLOOM
    val motionBlur = RuntimeCapability.MOTION_BLUR
    val effects = RuntimeCapability.EFFECTS
}
