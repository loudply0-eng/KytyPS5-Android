package com.kytyps5.android

/** Width policy uses usable panel width, not device orientation or hard-coded phone model. */
internal object LauncherLayoutPolicy {
    enum class Page { LIBRARY, CONTROLS }
    data class Layout(val split: Boolean, val libraryVisible: Boolean, val controlsVisible: Boolean)
    fun choose(widthDp: Int, fontScale: Float, selected: Page): Layout {
        val scale = fontScale.takeIf { it.isFinite() && it > 0f }?.coerceAtLeast(1f) ?: 1f
        val split = widthDp >= (720f * scale).toInt()
        return Layout(split, split || selected == Page.LIBRARY, split || selected == Page.CONTROLS)
    }
    fun messageLines(heightDp: Int, fontScale: Float): Int {
        val scale = fontScale.takeIf { it.isFinite() && it > 0f }?.coerceAtLeast(1f) ?: 1f
        return if (heightDp < (280f * scale).toInt()) 1 else 3
    }
    fun paletteColumns(widthDp: Int, fontScale: Float): Int {
        val scale = fontScale.takeIf { it.isFinite() && it > 0f }?.coerceAtLeast(1f) ?: 1f
        return (widthDp / (128f * scale)).toInt().coerceIn(1,3)
    }
}
