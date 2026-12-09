package com.narutostorm.cm.driver.test

import android.view.Surface

/** Jembatan JNI ke libnscm_vktest.so. Hanya dipakai di proses :drivertest. */
object NativeVkTest {
    init {
        System.loadLibrary("nscm_vktest")
    }

    @JvmStatic external fun nativeProbe(mode: String, driverDir: String?, libName: String?, hookDir: String, logPath: String, iterations: Int): String
    @JvmStatic external fun nativeRenderSurface(surface: Surface, durationMs: Int): String
    @JvmStatic external fun nativeCancel()
    @JvmStatic external fun nativeShutdown()
}
