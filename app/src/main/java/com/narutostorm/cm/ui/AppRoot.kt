package com.narutostorm.cm.ui

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Extension
import androidx.compose.material.icons.rounded.Home
import androidx.compose.material.icons.rounded.Memory
import androidx.compose.material.icons.rounded.MonitorHeart
import androidx.compose.material.icons.rounded.Save
import androidx.compose.material.icons.rounded.SportsEsports
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Snackbar
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.narutostorm.cm.AppContainer
import com.narutostorm.cm.R
import com.narutostorm.cm.ui.components.ChakraBackground
import com.narutostorm.cm.ui.screens.ControlsScreen
import com.narutostorm.cm.ui.screens.DiagnosticsScreen
import com.narutostorm.cm.ui.screens.DriversScreen
import com.narutostorm.cm.ui.screens.GraphicsScreen
import com.narutostorm.cm.ui.screens.HomeScreen
import com.narutostorm.cm.ui.screens.InventoryScreen
import com.narutostorm.cm.ui.screens.ModsScreen
import com.narutostorm.cm.ui.screens.SavesScreen
import com.narutostorm.cm.ui.theme.Nscm

enum class Screen(val label: String, val icon: ImageVector, val inRail: Boolean = true) {
    HOME("Beranda", Icons.Rounded.Home),
    GRAPHICS("Grafis", Icons.Rounded.Tune),
    CONTROLS("Kontrol", Icons.Rounded.SportsEsports),
    SAVES("Save", Icons.Rounded.Save),
    MODS("Mods", Icons.Rounded.Extension),
    DRIVERS("Driver", Icons.Rounded.Memory),
    DIAGNOSTICS("Diagnostik", Icons.Rounded.MonitorHeart),
    INVENTORY("Inventaris", Icons.Rounded.Home, inRail = false),
}

@Composable
fun AppRoot(c: AppContainer) {
    var screen by rememberSaveable { mutableStateOf(Screen.HOME) }
    val snack = remember { SnackbarHostState() }
    LaunchedEffect(Unit) { c.messages.flow.collect { snack.showSnackbar(it) } }

    ChakraBackground {
        Row(Modifier.fillMaxSize()) {
            NavRail(screen) { screen = it }
            Box(Modifier.weight(1f).fillMaxHeight()) {
                AnimatedContent(
                    targetState = screen,
                    transitionSpec = { (fadeIn(tween(220)) + slideInHorizontally(tween(220)) { it / 24 }) togetherWith fadeOut(tween(140)) },
                    label = "screen",
                ) { s ->
                    Box(Modifier.fillMaxSize().padding(start = 8.dp, end = 24.dp, top = 20.dp, bottom = 16.dp)) {
                        when (s) {
                            Screen.HOME -> HomeScreen(c, onOpenInventory = { screen = Screen.INVENTORY }, onNavigate = { screen = it })
                            Screen.INVENTORY -> InventoryScreen(c, onBack = { screen = Screen.HOME })
                            Screen.GRAPHICS -> GraphicsScreen(c)
                            Screen.CONTROLS -> ControlsScreen(c)
                            Screen.SAVES -> SavesScreen(c)
                            Screen.MODS -> ModsScreen(c)
                            Screen.DRIVERS -> DriversScreen(c)
                            Screen.DIAGNOSTICS -> DiagnosticsScreen(c)
                        }
                    }
                }
                SnackbarHost(snack, Modifier.align(Alignment.BottomCenter).padding(bottom = 16.dp)) {
                    Snackbar(it, containerColor = Nscm.Surface2, contentColor = Nscm.Text, actionColor = Nscm.Orange)
                }
            }
        }
    }
}

@Composable
private fun NavRail(current: Screen, onSelect: (Screen) -> Unit) {
    Column(
        Modifier.width(108.dp).fillMaxHeight().background(Brush.horizontalGradient(listOf(Nscm.Bg0.copy(alpha = 0.92f), Nscm.Bg0.copy(alpha = 0.55f))))
            .verticalScroll(rememberScrollState()).padding(vertical = 16.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        Image(
            painterResource(R.drawable.ic_launcher_art), "NarutoStorm CM",
            contentScale = ContentScale.Crop,
            modifier = Modifier.size(56.dp).clip(CircleShape).border(2.dp, Brush.sweepGradient(listOf(Nscm.Orange, Nscm.Cyan, Nscm.Orange)), CircleShape),
        )
        Text("NarutoStorm\nCM", color = Nscm.Text, fontSize = 11.sp, textAlign = TextAlign.Center, lineHeight = 13.sp)
        Spacer(Modifier.height(10.dp))
        Screen.entries.filter { it.inRail }.forEach { s ->
            val sel = current == s || (s == Screen.HOME && current == Screen.INVENTORY)
            Column(
                Modifier.width(88.dp).clip(RoundedCornerShape(18.dp))
                    .background(if (sel) Nscm.Cyan.copy(alpha = 0.14f) else Color.Transparent)
                    .border(1.dp, if (sel) Nscm.Cyan.copy(alpha = 0.6f) else Color.Transparent, RoundedCornerShape(18.dp))
                    .testTag("nav_${s.name}").clickable { onSelect(s) }.padding(vertical = 10.dp),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Icon(s.icon, s.label, tint = if (sel) Nscm.Cyan else Nscm.TextDim, modifier = Modifier.size(28.dp))
                Text(s.label, color = if (sel) Nscm.Text else Nscm.TextDim, style = MaterialTheme.typography.labelMedium, maxLines = 1)
            }
        }
        Spacer(Modifier.fillMaxWidth().height(8.dp))
    }
}
