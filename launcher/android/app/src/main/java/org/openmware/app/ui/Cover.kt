package org.openmware.app.ui

import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import org.openmware.app.R
import org.openmware.app.data.Game

/** The two colors of a game's generated cover: a hue that stays the same for the same game. */
private fun coverColors(game: Game): Pair<Color, Color> {
    val hue = game.coverSeed.toFloat()
    return Color.hsv(hue, 0.50f, 0.92f) to Color.hsv((hue + 32f) % 360f, 0.78f, 0.42f)
}

/**
 * A generated cover (the engine ships no artwork): a dusk gradient in the game's hue, soft light, and the first letter of
 * its name, large and faint. [scrim] darkens the lower part so text laid over it stays readable.
 */
@Composable
fun Cover(
    game: Game,
    modifier: Modifier = Modifier,
    shape: Shape = RoundedCornerShape(24.dp),
    scrim: Boolean = false,
    content: @Composable BoxScope.() -> Unit = {},
) {
    val (light, deep) = remember(game.id) { coverColors(game) }
    val letter = game.name.trim().take(1).uppercase().ifEmpty { "?" }
    val measurer = rememberTextMeasurer()
    Box(
        modifier
            .clip(shape)
            .drawWithCache {
                val base = Brush.linearGradient(listOf(light, deep), start = Offset.Zero, end = Offset(size.width, size.height))
                val glow = Brush.radialGradient(
                    listOf(Color.White.copy(alpha = 0.42f), Color.Transparent),
                    center = Offset(size.width * 0.82f, size.height * 0.08f), radius = size.maxDimension * 0.62f,
                )
                val dusk = Brush.radialGradient(
                    listOf(Color(0xFFFF8F86).copy(alpha = 0.30f), Color.Transparent),
                    center = Offset(size.width * 0.05f, size.height * 1.0f), radius = size.maxDimension * 0.7f,
                )
                val shade = Brush.verticalGradient(0.35f to Color.Transparent, 1f to Color.Black.copy(alpha = 0.55f))
                val text = measurer.measure(
                    letter,
                    TextStyle(fontSize = (size.height * 0.95f).toSp(), fontWeight = FontWeight.Black, color = Color.White.copy(alpha = 0.16f)),
                )
                onDrawBehind {
                    drawRect(base)
                    drawRect(dusk)
                    drawRect(glow)
                    drawText(text, topLeft = Offset(size.width - text.size.width * 0.92f, size.height - text.size.height * 0.86f))
                    if (scrim) drawRect(shade)
                }
            },
        content = content,
    )
}

/** The app icon (its adaptive layers, cropped to the visible part) in a rounded square. */
@Composable
fun AppIcon(size: Dp, modifier: Modifier = Modifier) {
    Box(modifier.size(size).clip(RoundedCornerShape(size * 0.28f))) {
        // The adaptive icon's layers, zoomed to the 72 dp that a launcher shows of the 108 dp canvas.
        val zoom = Modifier.fillMaxSize().graphicsLayer { scaleX = 1.5f; scaleY = 1.5f }
        Image(painterResource(R.mipmap.ic_launcher_background), contentDescription = null, modifier = zoom)
        Image(painterResource(R.mipmap.ic_launcher_foreground), contentDescription = null, modifier = zoom)
    }
}
