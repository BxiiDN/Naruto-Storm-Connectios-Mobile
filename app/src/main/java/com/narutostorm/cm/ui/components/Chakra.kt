package com.narutostorm.cm.ui.components

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import com.narutostorm.cm.ui.theme.Nscm
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin
import kotlin.random.Random

/**
 * Latar "chakra" ringan: dua cahaya radial (oranye & cyan) yang bergeser perlahan
 * dan partikel samar. Satu Canvas, tanpa bitmap: murah untuk GPU.
 */
@Composable
fun ChakraBackground(modifier: Modifier = Modifier, content: @Composable BoxScope.() -> Unit) {
    val t = rememberInfiniteTransition(label = "chakra")
    val phase by t.animateFloat(0f, 1f, infiniteRepeatable(tween(14000, easing = LinearEasing), RepeatMode.Restart), label = "phase")
    val particles = remember {
        val r = Random(7)
        List(26) { Triple(r.nextFloat(), r.nextFloat(), 0.5f + r.nextFloat()) }
    }
    Box(modifier.fillMaxSize()) {
        Canvas(Modifier.fillMaxSize()) {
            drawRect(Brush.verticalGradient(listOf(Nscm.Bg1, Nscm.Bg0)))
            val a = phase * 2f * PI.toFloat()
            val w = size.width
            val h = size.height
            drawCircle(
                Brush.radialGradient(listOf(Nscm.Orange.copy(alpha = 0.16f), Color.Transparent),
                    center = Offset(w * (0.18f + 0.04f * cos(a)), h * (0.88f + 0.03f * sin(a))), radius = h * 0.75f),
                radius = h * 0.75f, center = Offset(w * (0.18f + 0.04f * cos(a)), h * (0.88f + 0.03f * sin(a))),
            )
            drawCircle(
                Brush.radialGradient(listOf(Nscm.Cyan.copy(alpha = 0.13f), Color.Transparent),
                    center = Offset(w * (0.86f + 0.03f * sin(a)), h * (0.12f + 0.04f * cos(a))), radius = h * 0.7f),
                radius = h * 0.7f, center = Offset(w * (0.86f + 0.03f * sin(a)), h * (0.12f + 0.04f * cos(a))),
            )
            particles.forEachIndexed { i, (px, py, s) ->
                val y = ((py - phase * s) % 1f + 1f) % 1f
                val x = px + 0.01f * sin(a * 2 + i)
                val col = if (i % 3 == 0) Nscm.Orange else Nscm.Cyan
                drawCircle(col.copy(alpha = 0.22f * (1f - y)), radius = 1.6f * s * density, center = Offset(x * w, y * h))
            }
        }
        content()
    }
}
