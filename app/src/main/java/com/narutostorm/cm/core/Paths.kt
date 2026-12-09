package com.narutostorm.cm.core

import android.content.Context
import java.io.File

/** Semua data milik launcher (terpisah dari folder game). */
class AppPaths(context: Context) {
    val root: File = context.filesDir
    val config = File(root, "config")
    val scan = File(root, "scan")
    val savesRoot = File(root, "saves")
    val saveProfiles = File(savesRoot, "profiles")
    val saveBackups = File(savesRoot, "backups")
    val modsRoot = File(root, "mods")
    val modStore = File(modsRoot, "store")
    val drivers = File(root, "drivers")
    val diagnostics = File(root, "diagnostics")
    val driverTests = File(diagnostics, "driver_tests")
    val inputTests = File(diagnostics, "input_tests")
    val runtime = File(root, "runtime")
    val cacheImport: File = File(context.cacheDir, "import")

    fun ensure() {
        listOf(config, scan, saveProfiles, saveBackups, modStore, drivers, driverTests, inputTests, runtime, cacheImport)
            .forEach { it.mkdirs() }
    }
}
