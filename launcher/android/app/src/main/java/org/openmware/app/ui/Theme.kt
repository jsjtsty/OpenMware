package org.openmware.app.ui

import android.os.Build
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.dynamicDarkColorScheme
import androidx.compose.material3.dynamicLightColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext

// Before Android 12 (no wallpaper colors): a scheme from the app icon, dusk violet with a rose accent.
private val Light = lightColorScheme(
    primary = Color(0xFF5B4B8A), onPrimary = Color.White,
    primaryContainer = Color(0xFFE5DEFF), onPrimaryContainer = Color(0xFF17005A),
    secondary = Color(0xFF8C4A6A), onSecondary = Color.White,
    secondaryContainer = Color(0xFFFFD8E8), onSecondaryContainer = Color(0xFF38071F),
    tertiary = Color(0xFF8C4F2B), onTertiary = Color.White,
    tertiaryContainer = Color(0xFFFFDBC9), onTertiaryContainer = Color(0xFF331100),
    background = Color(0xFFFBF7FF), surface = Color(0xFFFBF7FF),
    surfaceContainerLowest = Color.White, surfaceContainerLow = Color(0xFFF6F1FA),
    surfaceContainer = Color(0xFFF0EBF4), surfaceContainerHigh = Color(0xFFEAE5EE),
    surfaceContainerHighest = Color(0xFFE4DFE9),
)
private val Dark = darkColorScheme(
    primary = Color(0xFFC9BEFF), onPrimary = Color(0xFF2E1E5B),
    primaryContainer = Color(0xFF443472), onPrimaryContainer = Color(0xFFE5DEFF),
    secondary = Color(0xFFFFB0D0), onSecondary = Color(0xFF55132F),
    secondaryContainer = Color(0xFF6F334F), onSecondaryContainer = Color(0xFFFFD8E8),
    tertiary = Color(0xFFFFB68E), onTertiary = Color(0xFF532203),
    tertiaryContainer = Color(0xFF703716), onTertiaryContainer = Color(0xFFFFDBC9),
    background = Color(0xFF141318), surface = Color(0xFF141318),
    surfaceContainerLowest = Color(0xFF0F0E13), surfaceContainerLow = Color(0xFF1C1B20),
    surfaceContainer = Color(0xFF201F25), surfaceContainerHigh = Color(0xFF2B292F),
    surfaceContainerHighest = Color(0xFF36343A),
)

/** Material 3, following the wallpaper on Android 12+ and the system's dark mode. */
@Composable
fun OpenMwareTheme(content: @Composable () -> Unit) {
    val dark = isSystemInDarkTheme()
    val scheme = when {
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S ->
            if (dark) dynamicDarkColorScheme(LocalContext.current) else dynamicLightColorScheme(LocalContext.current)
        dark -> Dark
        else -> Light
    }
    MaterialTheme(colorScheme = scheme, content = content)
}

/** The state colors (ready, keys missing, incomplete), readable on both light and dark surfaces. */
object StatusColors {
    @Composable fun ready() = if (isSystemInDarkTheme()) Color(0xFF7DDB8F) else Color(0xFF1E7A35)
    @Composable fun warning() = if (isSystemInDarkTheme()) Color(0xFFFFB866) else Color(0xFFA35300)
    @Composable fun error() = MaterialTheme.colorScheme.error
}
