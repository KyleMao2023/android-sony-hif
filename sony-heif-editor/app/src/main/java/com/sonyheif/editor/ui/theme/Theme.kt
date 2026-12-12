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
    val Bg = Color(0xFF0A0B0E)
    val Surface = Color(0xFF13151C)
    val SurfaceElevated = Color(0xFF1C202B)
    val CardBorder = Color(0xFF2A3040)
    val TextPrimary = Color(0xFFF3F5F8)
    val TextSecondary = Color(0xFF9BA3B4)
    val Accent = Color(0xFFFF6B2B)
    val HdrCyan = Color(0xFF38BDF8)
    val SuccessGreen = Color(0xFF34D399)
    val DangerRed = Color(0xFFF87171)
}

private val DarkScheme = darkColorScheme(
    primary = StudioColors.Accent,
    onPrimary = Color.White,
    secondary = StudioColors.HdrCyan,
    onSecondary = Color(0xFF06131D),
    background = StudioColors.Bg,
    onBackground = StudioColors.TextPrimary,
    surface = StudioColors.Surface,
    onSurface = StudioColors.TextPrimary,
    surfaceVariant = StudioColors.SurfaceElevated,
    onSurfaceVariant = StudioColors.TextSecondary,
    outline = StudioColors.CardBorder,
)

private val StudioTypography = Typography(
    titleLarge = TextStyle(
        fontSize = 20.sp,
        fontWeight = FontWeight.SemiBold,
        letterSpacing = (-0.3).sp,
        color = StudioColors.TextPrimary,
    ),
    titleMedium = TextStyle(
        fontSize = 15.sp,
        fontWeight = FontWeight.SemiBold,
        color = StudioColors.TextPrimary,
    ),
    bodyMedium = TextStyle(
        fontSize = 13.sp,
        fontWeight = FontWeight.Normal,
        color = StudioColors.TextSecondary,
    ),
    labelMedium = TextStyle(
        fontSize = 11.sp,
        fontWeight = FontWeight.Medium,
        fontFeatureSettings = "tnum",
        color = StudioColors.TextPrimary,
    ),
    labelSmall = TextStyle(
        fontSize = 10.sp,
        fontWeight = FontWeight.Medium,
        fontFeatureSettings = "tnum",
        color = StudioColors.TextSecondary,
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
