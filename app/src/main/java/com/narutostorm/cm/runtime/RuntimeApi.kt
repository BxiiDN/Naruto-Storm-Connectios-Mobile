package com.narutostorm.cm.runtime

import android.content.Context
import com.narutostorm.cm.graphics.GraphicsSettings
import kotlinx.serialization.Serializable

/**
 * Antarmuka integrasi runtime game (tahap berikutnya).
 *
 * Tahap launcher TIDAK berisi runtime. Runtime nanti cukup menyediakan kelas
 * [RuntimeRegistry.IMPLEMENTATION_CLASS] yang mengimplementasikan [GameRuntime]
 * (biasanya pembungkus JNI ke library native, lihat cpp/runtime_api/nscm_runtime_api.h).
 * Launcher lalu otomatis:
 *  - mengaktifkan tombol Main,
 *  - menonaktifkan opsi yang tidak ada di [RuntimeInfo.capabilities],
 *  - menyerahkan [LaunchConfig] (grafis, kontrol, save, mods, driver).
 */
enum class RuntimeCapability(val label: String) {
    INTERNAL_RESOLUTION("Resolusi internal"),
    RENDER_SCALE("Render scale"),
    ASPECT_RATIO("Rasio layar"),
    FPS_LIMIT("Batas FPS"),
    VSYNC("VSync"),
    FRAME_PACING("Frame pacing"),
    TEXTURE_QUALITY("Kualitas tekstur"),
    ANTI_ALIASING("Anti-aliasing"),
    ANISOTROPIC_FILTERING("Anisotropic filtering"),
    SHADOWS("Bayangan"),
    BLOOM("Bloom"),
    MOTION_BLUR("Motion blur"),
    EFFECTS("Kualitas efek"),
    TOUCH_CONTROLS("Kontrol sentuh"),
    GAMEPAD("Gamepad"),
    CUSTOM_DRIVER("Driver Vulkan kustom"),
    MODS("Mods"),
    SAVE_DIRECTORY("Direktori save launcher"),
}

@Serializable
data class RuntimeInfo(
    val id: String,
    val name: String,
    val version: String,
    /** Versi kontrak antarmuka; launcher ini memahami versi [RuntimeRegistry.SUPPORTED_ABI]. */
    val abiVersion: Int,
    val capabilities: Set<RuntimeCapability>,
)

sealed interface LaunchResult {
    data object Started : LaunchResult
    data class Failed(val reason: String) : LaunchResult
}

interface GameRuntime {
    val info: RuntimeInfo
    /** Pemeriksaan kompatibilitas nyata oleh runtime (bukan berdasarkan nama EXE). */
    fun checkGame(context: Context, config: LaunchConfig): String?
    fun launch(context: Context, config: LaunchConfig): LaunchResult
}

/** Konfigurasi lengkap yang diserahkan launcher ke runtime. Juga ditulis ke runtime/launch_config.json. */
@Serializable
data class LaunchConfig(
    val schemaVersion: Int = 1,
    val launcherVersion: String,
    val gameTreeUri: String?,
    val gameFolderLabel: String?,
    val detectedVersion: String?,
    val mainExecutableCandidate: String?,
    val graphics: GraphicsSettings,
    val touchLayoutId: String?,
    val touchLayoutFile: String?,
    val controllerProfilesFile: String?,
    val saveDirectory: String,
    val saveProfileName: String,
    val mods: List<LaunchMod>,
    val driver: LaunchDriver,
)

@Serializable
data class LaunchMod(val id: String, val name: String, val directory: String, val order: Int)

@Serializable
data class LaunchDriver(val id: String, val name: String, val directory: String?, val libraryName: String?, val isSystem: Boolean)

enum class OptionAvailability { PENDING_RUNTIME, SUPPORTED, UNSUPPORTED }

object CapabilityGate {
    fun availability(runtime: RuntimeInfo?, cap: RuntimeCapability): OptionAvailability = when {
        runtime == null -> OptionAvailability.PENDING_RUNTIME
        cap in runtime.capabilities -> OptionAvailability.SUPPORTED
        else -> OptionAvailability.UNSUPPORTED
    }

    fun isEditable(a: OptionAvailability) = a != OptionAvailability.UNSUPPORTED
}

object RuntimeRegistry {
    const val SUPPORTED_ABI = 1
    const val IMPLEMENTATION_CLASS = "com.narutostorm.cm.runtime.impl.NativeGameRuntime"

    sealed interface Status {
        data object NotInstalled : Status
        data class Incompatible(val info: RuntimeInfo, val reason: String) : Status
        data class Ready(val runtime: GameRuntime) : Status
        data class Broken(val reason: String) : Status
    }

    fun detect(context: Context): Status {
        val cls = try {
            Class.forName(IMPLEMENTATION_CLASS)
        } catch (_: ClassNotFoundException) {
            return Status.NotInstalled
        }
        return try {
            val rt = cls.getConstructor(Context::class.java).newInstance(context.applicationContext) as GameRuntime
            if (rt.info.abiVersion != SUPPORTED_ABI) {
                Status.Incompatible(rt.info, "Kontrak runtime v${rt.info.abiVersion}, launcher mendukung v$SUPPORTED_ABI")
            } else {
                Status.Ready(rt)
            }
        } catch (t: Throwable) {
            Status.Broken("Runtime gagal dimuat: ${t.javaClass.simpleName}: ${t.message}")
        }
    }
}
