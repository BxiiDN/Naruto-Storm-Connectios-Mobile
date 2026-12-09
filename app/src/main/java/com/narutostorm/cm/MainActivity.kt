package com.narutostorm.cm

import android.annotation.SuppressLint
import android.os.Bundle
import android.view.KeyEvent
import android.view.MotionEvent
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.core.view.WindowCompat
import androidx.core.view.WindowInsetsCompat
import androidx.core.view.WindowInsetsControllerCompat
import com.narutostorm.cm.runtime.RuntimeRegistry
import com.narutostorm.cm.ui.AppRoot
import com.narutostorm.cm.ui.theme.NscmTheme

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        WindowCompat.setDecorFitsSystemWindows(window, false)
        hideSystemBars()
        setContent { NscmTheme { AppRoot(container) } }
    }

    override fun onResume() {
        super.onResume()
        // Izin folder bisa dicabut / folder dipindahkan saat aplikasi di background.
        container.folder.refresh()
        container.runtimeStatus.value = RuntimeRegistry.detect(this)
        container.gamepads.refreshAll()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) hideSystemBars()
    }

    private fun hideSystemBars() {
        WindowInsetsControllerCompat(window, window.decorView).apply {
            hide(WindowInsetsCompat.Type.systemBars())
            systemBarsBehavior = WindowInsetsControllerCompat.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE
        }
    }

    // Override Activity.dispatchKeyEvent publik; peringatan RestrictedApi lint di sini adalah false positive androidx.
    @SuppressLint("RestrictedApi")
    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        container.gamepads.onKeyEvent(event) || super.dispatchKeyEvent(event)

    override fun dispatchGenericMotionEvent(ev: MotionEvent): Boolean =
        container.gamepads.onMotionEvent(ev) || super.dispatchGenericMotionEvent(ev)
}
