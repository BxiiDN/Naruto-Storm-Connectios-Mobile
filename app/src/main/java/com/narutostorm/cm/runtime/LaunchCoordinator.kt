package com.narutostorm.cm.runtime

import android.content.Context
import com.narutostorm.cm.BuildConfig
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.core.AppJson
import com.narutostorm.cm.core.AppLog
import com.narutostorm.cm.core.AtomicFiles
import com.narutostorm.cm.driver.DriverRepository
import java.io.File

/** Menyusun LaunchConfig dan meneruskannya ke runtime bila tersedia. */
class LaunchCoordinator(private val context: Context, private val c: AppContainer) {

    fun buildConfig(): LaunchConfig {
        val scan = c.scan.lastResult.value
        val drv = c.drivers.active()
        val layout = c.controls.active
        return LaunchConfig(
            launcherVersion = BuildConfig.VERSION_NAME,
            gameTreeUri = c.folder.state.value.config.treeUri,
            gameFolderLabel = c.folder.state.value.config.label,
            detectedVersion = scan?.detectedVersion,
            mainExecutableCandidate = scan?.mainExeCandidate,
            graphics = c.graphics.settings.value,
            touchLayoutId = layout.id,
            touchLayoutFile = c.controls.file.absolutePath,
            controllerProfilesFile = File(c.paths.config, "gamepads.json").absolutePath,
            saveDirectory = c.saves.runtimeSaveDir().absolutePath,
            saveProfileName = c.saves.active.name,
            mods = c.mods.enabledInOrder().mapIndexed { i, m -> LaunchMod(m.meta.id, m.meta.name, File(m.dir, "files").absolutePath, i) },
            driver = if (drv == null) LaunchDriver(DriverRepository.SYSTEM_ID, DriverRepository.SYSTEM_NAME, null, null, true)
            else LaunchDriver(drv.id, drv.meta.name, c.drivers.dirOf(drv.id).absolutePath + "/", drv.meta.libraryName, false),
        )
    }

    /** Mengembalikan pesan untuk pengguna. Tidak pernah berpura-pura menjalankan game. */
    fun play(): String {
        val cfg = buildConfig()
        runCatching { AtomicFiles.writeText(File(c.paths.runtime, "launch_config.json"), AppJson.encodeToString(LaunchConfig.serializer(), cfg)) }
        return when (val st = RuntimeRegistry.detect(context)) {
            RuntimeRegistry.Status.NotInstalled -> "Runtime game belum terpasang"
            is RuntimeRegistry.Status.Broken -> st.reason
            is RuntimeRegistry.Status.Incompatible -> st.reason
            is RuntimeRegistry.Status.Ready -> {
                st.runtime.checkGame(context, cfg)?.let { return it }
                when (val r = st.runtime.launch(context, cfg)) {
                    LaunchResult.Started -> "Runtime dijalankan"
                    is LaunchResult.Failed -> r.reason
                }
            }
        }.also { AppLog.i("Launch", it) }
    }
}
