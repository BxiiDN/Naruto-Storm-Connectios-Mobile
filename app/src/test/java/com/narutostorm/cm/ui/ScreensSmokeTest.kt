package com.narutostorm.cm.ui

import android.graphics.Bitmap
import android.graphics.Canvas
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.narutostorm.cm.MainActivity
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.File

/**
 * Smoke test: setiap layar dirender tanpa crash pada ukuran layar Pad 6 (landscape, ~1280x800 dp).
 * Tangkapan layar disimpan ke build/screens jika NSCM_SCREENS diset (untuk dicek manual).
 */
@RunWith(AndroidJUnit4::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [34], qualifiers = "w1280dp-h800dp-land-xhdpi")
class ScreensSmokeTest {
    @get:Rule val rule = createAndroidComposeRule<MainActivity>()

    private fun shot(name: String) {
        rule.mainClock.advanceTimeBy(200)
        val dir = System.getenv("NSCM_SCREENS") ?: return
        var bmp: Bitmap? = null
        rule.activityRule.scenario.onActivity { a ->
            val v = a.window.decorView
            bmp = Bitmap.createBitmap(v.width, v.height, Bitmap.Config.ARGB_8888).also { v.draw(Canvas(it)) }
        }
        File(dir).mkdirs()
        File(dir, "$name.png").outputStream().use { bmp!!.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }

    private fun go(screen: Screen) {
        rule.onNodeWithTag("nav_${screen.name}").performClick()
        rule.mainClock.advanceTimeBy(1000)
    }

    @Test fun allScreensRender() {
        // Animasi chakra berjalan terus; jam dimajukan manual.
        rule.mainClock.autoAdvance = false
        rule.mainClock.advanceTimeBy(1500)
        shot("01_home")
        rule.onNodeWithText("MAIN", substring = true, ignoreCase = true).performClick()
        rule.mainClock.advanceTimeBy(600)
        // Dialog: judul "Runtime game belum terpasang" + penjelasan; tidak ada gameplay.
        rule.onNodeWithText("Tidak ada game yang dijalankan", substring = true).assertExists()
        rule.onNodeWithText("Mengerti").performClick()
        rule.mainClock.advanceTimeBy(600)

        go(Screen.GRAPHICS); shot("03_graphics")
        go(Screen.CONTROLS); shot("04_controls_editor")
        listOf("Simulasi input" to "05_controls_sim", "Gamepad" to "06_controls_gamepad", "Bluetooth" to "07_controls_bt").forEach { (t, n) ->
            rule.onNodeWithText(t).performClick(); rule.mainClock.advanceTimeBy(800); shot(n)
        }
        go(Screen.SAVES); shot("08_saves")
        go(Screen.MODS); shot("09_mods")
        go(Screen.DRIVERS); shot("10_drivers")
        go(Screen.DIAGNOSTICS); shot("11_diagnostics")
    }
}
