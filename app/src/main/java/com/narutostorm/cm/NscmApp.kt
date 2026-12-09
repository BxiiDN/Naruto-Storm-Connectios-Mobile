package com.narutostorm.cm

import android.app.Application
import android.content.Context
import com.narutostorm.cm.controls.ControlsRepository
import com.narutostorm.cm.core.AppLog
import com.narutostorm.cm.core.AppPaths
import com.narutostorm.cm.core.UiMessages
import com.narutostorm.cm.diagnostics.DiagnosticsRepository
import com.narutostorm.cm.driver.DriverRepository
import com.narutostorm.cm.driver.test.DriverTestRepository
import com.narutostorm.cm.game.GameFolderRepository
import com.narutostorm.cm.game.ScanRepository
import com.narutostorm.cm.gamepad.BluetoothPairing
import com.narutostorm.cm.gamepad.GamepadRepository
import com.narutostorm.cm.graphics.GraphicsRepository
import com.narutostorm.cm.mods.ModRepository
import com.narutostorm.cm.runtime.LaunchCoordinator
import com.narutostorm.cm.runtime.RuntimeRegistry
import com.narutostorm.cm.saves.SaveRepository
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.launch

class AppContainer(context: Context) {
    val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    val paths = AppPaths(context).also { it.ensure() }
    val messages = UiMessages()
    val folder = GameFolderRepository(context, paths, messages)
    val scan = ScanRepository(context, paths, scope, messages)
    val graphics = GraphicsRepository(paths, messages)
    val controls = ControlsRepository(paths, messages)
    val gamepads = GamepadRepository(context, paths, messages)
    val bluetooth = BluetoothPairing(context)
    val saves = SaveRepository(context, paths)
    val mods = ModRepository(context, paths)
    val drivers = DriverRepository(context, paths)
    val driverTests = DriverTestRepository(context, paths)
    val diagnostics = DiagnosticsRepository(context, paths)
    val launcher = LaunchCoordinator(context, this)
    val runtimeStatus = MutableStateFlow(RuntimeRegistry.detect(context))

    init {
        scope.launch {
            mods.reload()
            drivers.reload()
            driverTests.reload()
        }
    }
}

class NscmApp : Application() {
    lateinit var container: AppContainer
        private set

    override fun onCreate() {
        super.onCreate()
        // Proses :drivertest hanya menjalankan uji Vulkan; tidak memuat repositori launcher.
        if (getProcessName().endsWith(":drivertest")) return
        AppLog.init(java.io.File(filesDir, "diagnostics"))
        container = AppContainer(this)
        container.gamepads.start()
        AppLog.i("App", "Launcher dimulai ${BuildConfig.VERSION_NAME}")
    }
}

val Context.container: AppContainer get() = (applicationContext as NscmApp).container
