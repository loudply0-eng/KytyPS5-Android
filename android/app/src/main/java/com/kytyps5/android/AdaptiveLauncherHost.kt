package com.kytyps5.android

import android.app.Activity
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.LinearLayout

/** Single existing view hierarchy survives orientation changes; wide windows use both panes. */
internal class AdaptiveLauncherHost(
    activity: Activity, controls: View, library: View, initialPage: LauncherLayoutPolicy.Page,
    arabic: Boolean, private val onPageChanged: (LauncherLayoutPolicy.Page) -> Unit,
) : LinearLayout(activity) {
    private var selected = initialPage
    private var last: LauncherLayoutPolicy.Layout? = null
    private val controlsPane = controls
    private val libraryPane = library
    private val nav = LinearLayout(activity).apply { orientation = HORIZONTAL }
    private val libraryButton = Button(activity).apply {
        text = if (arabic) "مكتبة الألعاب" else "Game library"
        setOnClickListener { select(LauncherLayoutPolicy.Page.LIBRARY) }
    }
    private val controlsButton = Button(activity).apply {
        text = if (arabic) "الإعداد والتحكم" else "Setup & controls"
        setOnClickListener { select(LauncherLayoutPolicy.Page.CONTROLS) }
    }
    private val panes = LinearLayout(activity)
    init {
        orientation = VERTICAL
        nav.addView(libraryButton, LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        nav.addView(controlsButton, LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        addView(nav, LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT))
        panes.addView(controlsPane)
        panes.addView(libraryPane)
        addView(panes, LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f))
        applyLayout(resources.configuration.screenWidthDp)
    }
    private fun select(page: LauncherLayoutPolicy.Page) {
        selected = page
        onPageChanged(page)
        applyLayout(actualWidthDp())
    }
    private fun actualWidthDp() = if (width > 0) (width / resources.displayMetrics.density).toInt() else resources.configuration.screenWidthDp
    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) {
        super.onSizeChanged(w, h, oldw, oldh)
        if (w != oldw) post { applyLayout(actualWidthDp()) }
    }
    private fun applyLayout(widthDp: Int) {
        val next = LauncherLayoutPolicy.choose(widthDp, resources.configuration.fontScale, selected)
        libraryButton.isSelected = selected == LauncherLayoutPolicy.Page.LIBRARY
        controlsButton.isSelected = selected == LauncherLayoutPolicy.Page.CONTROLS
        libraryButton.isEnabled = selected != LauncherLayoutPolicy.Page.LIBRARY
        controlsButton.isEnabled = selected != LauncherLayoutPolicy.Page.CONTROLS
        if (last == next) return
        last = next
        nav.visibility = if (next.split) GONE else VISIBLE
        panes.orientation = if (next.split) HORIZONTAL else VERTICAL
        fun params() = if (next.split) LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f)
            else LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f)
        controlsPane.layoutParams = params()
        libraryPane.layoutParams = params()
        controlsPane.visibility = if (next.controlsVisible) VISIBLE else GONE
        libraryPane.visibility = if (next.libraryVisible) VISIBLE else GONE
    }
}
