package com.narutostorm.cm.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

object Nscm {
    val Bg0 = Color(0xFF060A14)
    val Bg1 = Color(0xFF0A1222)
    val Surface = Color(0xFF0F1A30)
    val Surface2 = Color(0xFF15233F)
    val Outline = Color(0xFF243A61)
    val Orange = Color(0xFFFF7A1A)
    val OrangeLight = Color(0xFFFFA64D)
    val Cyan = Color(0xFF22D3EE)
    val CyanDim = Color(0xFF0E7490)
    val Text = Color(0xFFE8F1FF)
    val TextDim = Color(0xFF93A4C3)
    val Success = Color(0xFF34D399)
    val Warning = Color(0xFFFBBF24)
    val Error = Color(0xFFF87171)
}

private val scheme = darkColorScheme(
    primary = Nscm.Orange,
    onPrimary = Color(0xFF1A0B00),
    secondary = Nscm.Cyan,
    onSecondary = Color(0xFF00222A),
    tertiary = Nscm.OrangeLight,
    background = Nscm.Bg0,
    onBackground = Nscm.Text,
    surface = Nscm.Surface,
    onSurface = Nscm.Text,
    surfaceVariant = Nscm.Surface2,
    onSurfaceVariant = Nscm.TextDim,
    surfaceContainer = Nscm.Surface,
    surfaceContainerHigh = Nscm.Surface2,
    surfaceContainerHighest = Nscm.Surface2,
    outline = Nscm.Outline,
    outlineVariant = Nscm.Outline,
    error = Nscm.Error,
)

private val base = Typography()
private val typography = Typography(
    displaySmall = base.displaySmall.copy(fontWeight = FontWeight.Black, letterSpacing = 0.5.sp),
    headlineMedium = base.headlineMedium.copy(fontWeight = FontWeight.ExtraBold),
    headlineSmall = base.headlineSmall.copy(fontWeight = FontWeight.Bold),
    titleLarge = base.titleLarge.copy(fontWeight = FontWeight.Bold),
    titleMedium = base.titleMedium.copy(fontWeight = FontWeight.SemiBold),
    labelLarge = base.labelLarge.copy(fontWeight = FontWeight.Bold, fontSize = 15.sp),
    bodyLarge = base.bodyLarge.copy(fontSize = 16.sp),
    bodyMedium = base.bodyMedium.copy(fontSize = 14.sp),
)

val MonoStyle = TextStyle(fontFamily = androidx.compose.ui.text.font.FontFamily.Monospace, fontSize = 12.sp)

@Composable
fun NscmTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = scheme, typography = typography, content = content)
}
