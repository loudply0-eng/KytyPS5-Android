package com.kytyps5.android

import android.app.Activity
import android.app.AlertDialog
import android.text.Editable
import android.text.TextWatcher
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.EditText
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

/** Local-only help. Text is available offline and no setting is modified by opening it. */
internal class LauncherHelpUi(private val activity: Activity, private val arabic: Boolean) {
    private fun tr(en: String, ar: String) = if (arabic) ar else en
    private fun textLayout(view: View) { view.layoutDirection=if(arabic) View.LAYOUT_DIRECTION_RTL else View.LAYOUT_DIRECTION_LTR }
    fun button(topic: LauncherHelpCatalog.Topic): Button = Button(activity).apply {
        text=tr("Help: ","شرح: ")+LauncherHelpCatalog.entry(topic).title(arabic)
        isAllCaps=false
        setOnClickListener { show(topic) }
    }
    fun centerButton(): Button = Button(activity).apply {
        text=tr("Offline help & beginner guide","دليل الاستخدام والشرح بدون إنترنت")
        isAllCaps=false
        setOnClickListener { showCenter() }
    }
    fun show(topic: LauncherHelpCatalog.Topic) {
        val entry=LauncherHelpCatalog.entry(topic)
        val dialog = AlertDialog.Builder(activity).setTitle(entry.title(arabic)).setMessage(entry.body(arabic))
            .setPositiveButton(android.R.string.ok,null).show()
        dialog.window?.decorView?.let(::textLayout)
    }
    private fun showCenter() {
        val results=LinearLayout(activity).apply { orientation=LinearLayout.VERTICAL }
        val root=LinearLayout(activity).apply {
            orientation=LinearLayout.VERTICAL
            textLayout(this)
            val d=resources.displayMetrics.density
            setPadding((16*d).toInt(),(8*d).toInt(),(16*d).toInt(),(8*d).toInt())
        }
        val search=EditText(activity).apply {
            hint=tr("Search descriptions…","ابحث في الشروحات…")
            setSingleLine(true)
        }
        fun refresh(q: String) {
            results.removeAllViews()
            val entries=LauncherHelpCatalog.search(q,arabic)
            entries.forEach { results.addView(button(it.topic),ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,ViewGroup.LayoutParams.WRAP_CONTENT)) }
            if(entries.isEmpty()) results.addView(TextView(activity).apply { text=tr("No matching help topic","لا توجد نتائج مطابقة") })
        }
        root.addView(search,ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,ViewGroup.LayoutParams.WRAP_CONTENT))
        root.addView(results,ViewGroup.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,ViewGroup.LayoutParams.WRAP_CONTENT))
        search.addTextChangedListener(object:TextWatcher {
            override fun beforeTextChanged(s:CharSequence?,start:Int,count:Int,after:Int) {}
            override fun onTextChanged(s:CharSequence?,start:Int,before:Int,count:Int) { refresh(s?.toString().orEmpty()) }
            override fun afterTextChanged(s:Editable?) {}
        })
        refresh("")
        AlertDialog.Builder(activity).setTitle(tr("Offline help","دليل الاستخدام بدون إنترنت"))
            .setView(ScrollView(activity).apply { textLayout(this); addView(root) })
            .setPositiveButton(android.R.string.ok,null).show()
    }
}
