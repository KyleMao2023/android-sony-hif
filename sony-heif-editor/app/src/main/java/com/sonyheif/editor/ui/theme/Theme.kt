package com.sonyheif.editor.ui.theme

import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp

object StudioColors {
    val Bg = Color(0xFF090A0D)
    val Surface = Color(0xFF13161E)
    val SurfaceElevated = Color(0xFF181C26)
    val CardBorder = Color(0xFF252A38)
    val TextPrimary = Color(0xFFECEFF4)
    val TextSecondary = Color(0xFFA9B1C3)
    val Accent = Color(0xFFFF7A3D)
    val HdrCyan = Color(0xFF56CCF2)
    val SuccessGreen = Color(0xFF34D399)
    val DangerRed = Color(0xFFF87171)
}

private val DarkScheme = darkColorScheme(
    primary = Color(0xFFFF7A3D),
    onPrimary = Color(0xFF3E1300),
    primaryContainer = Color(0xFF5D2205),
    onPrimaryContainer = Color(0xFFFFDBCC),
    secondary = Color(0xFF56CCF2),
    onSecondary = Color(0xFF003547),
    secondaryContainer = Color(0xFF004D65),
    onSecondaryContainer = Color(0xFFC4E7FF),
    tertiary = Color(0xFF34D399),
    onTertiary = Color(0xFF003824),
    background = Color(0xFF090A0D),
    onBackground = Color(0xFFECEFF4),
    surface = Color(0xFF0F1117),
    onSurface = Color(0xFFECEFF4),
    surfaceVariant = Color(0xFF232734),
    onSurfaceVariant = Color(0xFFA9B1C3),
    surfaceContainerLowest = Color(0xFF090A0D),
    surfaceContainerLow = Color(0xFF13161E),
    surfaceContainer = Color(0xFF181C26),
    surfaceContainerHigh = Color(0xFF212633),
    surfaceContainerHighest = Color(0xFF2B3141),
    outline = Color(0xFF3C4356),
    outlineVariant = Color(0xFF252A38),
    error = Color(0xFFF87171),
    onError = Color(0xFF470808),
)

private val StudioTypography = Typography(
    titleLarge = TextStyle(
        fontSize = 21.sp,
        fontWeight = FontWeight.SemiBold,
        letterSpacing = (-0.3).sp,
    ),
    titleMedium = TextStyle(
        fontSize = 15.sp,
        fontWeight = FontWeight.SemiBold,
        letterSpacing = (-0.1).sp,
    ),
    titleSmall = TextStyle(
        fontSize = 13.sp,
        fontWeight = FontWeight.SemiBold,
    ),
    bodyMedium = TextStyle(
        fontSize = 13.sp,
        fontWeight = FontWeight.Normal,
        lineHeight = 18.sp,
    ),
    bodySmall = TextStyle(
        fontSize = 12.sp,
        fontWeight = FontWeight.Normal,
        lineHeight = 16.sp,
    ),
    labelLarge = TextStyle(
        fontSize = 13.sp,
        fontWeight = FontWeight.Medium,
        fontFeatureSettings = "tnum",
    ),
    labelMedium = TextStyle(
        fontSize = 12.sp,
        fontWeight = FontWeight.Medium,
        fontFeatureSettings = "tnum",
    ),
    labelSmall = TextStyle(
        fontSize = 10.sp,
        fontWeight = FontWeight.Medium,
        fontFeatureSettings = "tnum",
    ),
)

@Composable
fun SonyEditorTheme(content: @Composable () -> Unit) {
    MaterialTheme(
        colorScheme = DarkScheme,
        typography = StudioTypography,
        content = content,
    )
}
