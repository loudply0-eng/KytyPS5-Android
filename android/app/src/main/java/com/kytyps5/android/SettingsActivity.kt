package com.kytyps5.android

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import androidx.core.content.FileProvider
import android.content.pm.ActivityInfo
import android.content.res.ColorStateList
import android.graphics.Color
import android.os.Bundle
import android.view.View
import android.view.ViewGroup
import android.widget.Button
import android.widget.FrameLayout
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView

/** User-facing settings for PS5 Game Hub. Internal engine identifiers are never shown here. */
class SettingsActivity : Activity() {
    private lateinit var preferences: LauncherSettings
    private lateinit var updater: InAppUpdater
    private val colors = listOf(
        "Blue" to 0xFF1976D2.toInt(), "Purple" to 0xFF7E57C2.toInt(),
        "Red" to 0xFFE53935.toInt(), "Green" to 0xFF43A047.toInt(),
        "Cyan" to 0xFF00ACC1.toInt(), "Orange" to 0xFFFB8C00.toInt(),
        "Pink" to 0xFFD81B60.toInt(), "Gold" to 0xFFFFB300.toInt(),
        "Teal" to 0xFF00897B.toInt(), "Indigo" to 0xFF3949AB.toInt(),
        "White" to 0xFFEEEEEE.toInt(), "Grey" to 0xFF757575.toInt(),
    )

    private val language get() = preferences.language
    private val accent get() = preferences.accentColor
    private fun tr(value: String): String = LauncherI18n.translate(value, language)

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        preferences = LauncherSettings(this)
        applyOrientation()
        updater = InAppUpdater(this, savedInstanceState)
        setContentView(buildScreen())
    }

    override fun onResume() {
        super.onResume()
        updater.onResume()
    }

    override fun onSaveInstanceState(outState: Bundle) {
        updater.onSaveInstanceState(outState)
        super.onSaveInstanceState(outState)
    }

    private fun buildScreen(): View {
        val root = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            layoutDirection = if (LauncherI18n.isRtl(language)) View.LAYOUT_DIRECTION_RTL else View.LAYOUT_DIRECTION_LTR
            setPadding(dp(18), dp(20), dp(18), dp(20))
            setBackgroundColor(Color.rgb(18, 20, 27))
        }
        val help = LauncherHelpUi(this, language == "ar")
        root.addView(text("PS5 Game Hub", 25f, true))
        root.addView(text(tr("Settings"), 19f, true))
        root.addView(help.centerButton())
        root.addView(section(tr("Updates")))
        root.addView(toggleButton(
            tr("Automatically check and download updates"),
            preferences.autoUpdatesEnabled
        ) { preferences.autoUpdatesEnabled = it })
        root.addView(updater.buildPanel())
        root.addView(help.button(LauncherHelpCatalog.Topic.UPDATES))

        root.addView(section(tr("Language")))
        root.addView(actionButton(tr("Choose language") + ": " + LauncherI18n.nativeName(language)) {
            chooseLanguage()
        })

        root.addView(help.button(LauncherHelpCatalog.Topic.LANGUAGE))
        root.addView(section(if (language == "ar") "اتجاه الشاشة" else "Screen orientation"))
        root.addView(actionButton((if (language == "ar") "اختيار الاتجاه: " else "Orientation: ") + orientationLabel()) { chooseOrientation() })
        root.addView(text(if (language == "ar") "التلقائي يتبع تدوير الجهاز. يبقى وضع اللعب مستقلاً." else "Automatic follows device rotation. Game orientation remains independent.", 13f, false))

        root.addView(help.button(LauncherHelpCatalog.Topic.ORIENTATION))
        root.addView(section(tr("Interface color")))
        root.addView(text(tr("Choose an accent color. Your choice is saved automatically."), 13f, false))
        val palette = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        colors.chunked(LauncherLayoutPolicy.paletteColumns(resources.configuration.screenWidthDp - 36, resources.configuration.fontScale)).forEach { rowColors ->
            val row = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
            rowColors.forEach { (name, color) ->
                val selected = preferences.accentColor == color
                val button = Button(this).apply {
                    text = (if (selected) "✓ " else "") + tr(name)
                    textSize = 12f
                    setTextColor(if (name == "White" || name == "Gold" || name == "Cyan") Color.BLACK else Color.WHITE)
                    backgroundTintList = ColorStateList.valueOf(color)
                    setOnClickListener {
                        preferences.accentColor = color
                        recreate()
                    }
                }
                button.minHeight = dp(48)
                row.addView(button, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f).apply {
                    setMargins(dp(3), dp(3), dp(3), dp(3))
                })
            }
            palette.addView(row)
        }
        root.addView(palette)
        root.addView(help.button(LauncherHelpCatalog.Topic.ACCENT))

        root.addView(section(if (language == "ar") "سجل اللعبة" else "Game diagnostics"))
        root.addView(actionButton(if (language == "ar") "مراجعة ومشاركة تقارير التشخيص" else "Review and share diagnostic reports") { shareGameLog() })
        root.addView(actionButton(if (language == "ar") "حذف سجلات التشخيص" else "Delete diagnostic logs") { confirmClearLogs() })

        root.addView(help.button(LauncherHelpCatalog.Topic.DIAGNOSTICS))
        root.addView(section(if (language == "ar") "دليل الاستخدام" else "User guide"))
        root.addView(actionButton(if (language == "ar") "تعلم استخدام التطبيق والإعدادات" else "Learn the app and its settings") { showBeginnerGuide() })

        root.addView(section(tr("About")))
        root.addView(actionButton(tr("App information and changelog")) { showAbout() })
        root.addView(help.button(LauncherHelpCatalog.Topic.ABOUT))
        root.addView(actionButton(tr("Back")) { finish() })
        // Keep the complete settings page reachable on short screens and in landscape.
        // Explicit child layout params prevent the ScrollView from measuring the content as a
        // viewport-sized child, which can make the lower settings appear unreachable.
        return ScrollView(this).apply {
            layoutDirection = root.layoutDirection
            isFillViewport = true
            isSmoothScrollingEnabled = true
            isVerticalScrollBarEnabled = true
            overScrollMode = View.OVER_SCROLL_IF_CONTENT_SCROLLS
            clipToPadding = false
            setPadding(0, dp(8), 0, dp(20))
            addView(
                root,
                FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.WRAP_CONTENT,
                ),
            )
        }
    }

    private fun applyOrientation() {
        requestedOrientation = when (preferences.interfaceOrientation) {
            "portrait" -> ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
            "landscape" -> ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE
            else -> ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
        }
    }

    private fun orientationLabel(): String = when (preferences.interfaceOrientation) {
        "portrait" -> if (language == "ar") "عمودي" else "Portrait"
        "landscape" -> if (language == "ar") "أفقي" else "Landscape"
        else -> if (language == "ar") "تلقائي" else "Automatic"
    }

    private fun chooseOrientation() {
        val values = arrayOf("auto", "portrait", "landscape")
        val names = if (language == "ar") arrayOf("تلقائي", "عمودي", "أفقي")
                    else arrayOf("Automatic", "Portrait", "Landscape")
        AlertDialog.Builder(this)
            .setTitle(if (language == "ar") "اتجاه الشاشة" else "Screen orientation")
            .setSingleChoiceItems(names, values.indexOf(preferences.interfaceOrientation)) { dialog, index ->
                preferences.interfaceOrientation = values[index]
                dialog.dismiss()
                applyOrientation()
                recreate()
            }
            .setNegativeButton(tr("Cancel"), null)
            .show()
    }

    private fun chooseLanguage() {
        val options = LauncherI18n.languages
        val labels = options.map { it.nativeName + "  (" + it.englishName + ")" }.toTypedArray()
        val selected = options.indexOfFirst { it.code == language }.coerceAtLeast(0)
        AlertDialog.Builder(this)
            .setTitle(tr("Choose language"))
            .setSingleChoiceItems(labels, selected) { dialog, which ->
                preferences.language = options[which].code
                dialog.dismiss()
                recreate()
            }
            .setNegativeButton(tr("Cancel"), null)
            .show()
    }

    private fun confirmClearLogs() {
        AlertDialog.Builder(this)
            .setTitle(if (language == "ar") "حذف سجلات التشخيص؟" else "Delete diagnostic logs?")
            .setMessage(if (language == "ar") "سيتم حذف السجلات الحالية والسابقة وفحص الحزمة من الجهاز. لا يمكن التراجع." else "This deletes current, previous and package-inspection local logs. This cannot be undone.")
            .setNegativeButton(tr("Cancel"), null)
            .setPositiveButton(if (language == "ar") "حذف" else "Delete") { _, _ ->
                val ok = GameDiagnosticLog(this).clear()
                AlertDialog.Builder(this)
                    .setMessage(if (ok) {
                        if (language == "ar") "تم حذف السجلات." else "Logs deleted."
                    } else {
                        if (language == "ar") "تعذر حذف بعض السجلات." else "Some logs could not be deleted."
                    })
                    .setPositiveButton(tr("OK"), null).show()
            }.show()
    }

    private fun shareGameLog() {
        val logs = GameDiagnosticLog(this)
        val files = logs.files().filter { logs.preview(it.name) != null }
        if (files.isEmpty()) {
            AlertDialog.Builder(this)
                .setMessage(if (language == "ar") "لا يوجد تقرير آمن جديد بعد. افحص حزمة أو حاول تشغيل لعبة." else "No new safe report yet. Inspect a package or try launching a game.")
                .setPositiveButton(tr("OK"), null).show()
            return
        }
        AlertDialog.Builder(this).setTitle(if (language == "ar") "اختر التقرير" else "Choose report")
            .setItems(files.map { when(it.name) {
                "latest.txt" -> if(language=="ar") "آخر جلسة" else "Latest session"
                "previous.txt" -> if(language=="ar") "الجلسة السابقة" else "Previous session"
                else -> if(language=="ar") "فحص الحزمة" else "Package inspection"
            } }.toTypedArray()) { _, i ->
                val file = files[i]
                val preview = logs.preview(file.name)
                if(preview != null) AlertDialog.Builder(this)
                    .setTitle(if(language=="ar") "راجع التقرير قبل المشاركة" else "Review before sharing")
                    .setMessage(preview).setNegativeButton(tr("Cancel"),null)
                    .setPositiveButton(if(language=="ar") "مشاركة TXT" else "Share TXT") { _, _ ->
                        runCatching {
                            // The selected report must still match the preview.
                            val snapshot = logs.export(file.name, preview) ?: error("report changed")
                            val uri = FileProvider.getUriForFile(this, "$packageName.fileprovider", snapshot)
                            val send = Intent(Intent.ACTION_SEND).apply {
                                type = "text/plain"
                                putExtra(Intent.EXTRA_STREAM, uri)
                                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                            }
                            startActivity(Intent.createChooser(send, if (language == "ar") "مشاركة سجل اللعبة" else "Share game log"))
                        }.onFailure { AlertDialog.Builder(this)
                            .setMessage(if(language=="ar") "تعذرت مشاركة التقرير." else "Could not share the report.")
                            .setPositiveButton(tr("OK"),null).show() }
                    }.show()
            }.setNegativeButton(tr("Cancel"),null).show()
    }

    private fun showBeginnerGuide() {
        val arabic = language == "ar"
        val title = if (arabic) "دليل PS5 Game Hub للمبتدئين" else "PS5 Game Hub beginner guide"
        val guide = if (arabic) """
            1. مكتبة الألعاب: اختر مجلد ألعابك ثم انتظر انتهاء الفحص. ظهور اللعبة لا يعني أنها قابلة للتشغيل.
            
            2. ملفات PKG وFPKG: يمكن فحص بعض الحزم وقراءة الحزم غير المشفرة المدعومة. الحزم التجارية المشفرة أو صيغ الضغط غير المدعومة قد لا تعمل. لا تفك حماية الألعاب.
            
            3. إعدادات الرسوميات: ابدأ بتعريف الجهاز الافتراضي. تغيير تعريف GPU قد يساعد بعض الأجهزة وقد يسبب أعطالاً على أجهزة أخرى.
            
            4. الدقة ومقياس العرض: القيم الأقل قد تقلل الحمل الرسومي، لكنها لا تعالج عدم توافق اللعبة مع المحرك.
            
            5. اتجاه الشاشة: تلقائي يتبع تدوير الهاتف؛ عمودي أو أفقي يثبت واجهة المكتبة والإعدادات. شاشة اللعب لها إعداد مستقل.
            
            6. التحديثات: تحقق من الإصدار الرسمي داخل الإعدادات. لا تثبت APK مجهول المصدر.
            
            7. عند فشل لعبة: دوّن اسم اللعبة ونوع الحزمة والخطأ ومرحلة الفشل. لا تشارك مفاتيح التوقيع أو ملفات الترخيص أو بياناتك الخاصة.
            
            ملاحظة: هذا محاكي تجريبي؛ نجاح فحص الحزمة أو بناء التطبيق لا يثبت تشغيل ألعاب PS5 التجارية.
        """.trimIndent() else """
            1. Library: select your games folder and wait for scanning. A listed game is not necessarily playable.
            
            2. PKG/FPKG: some packages can be inspected and supported unencrypted content may be read. Encrypted retail packages and unsupported compression may not run. No DRM bypass is provided.
            
            3. Graphics: start with the system GPU driver. Alternative drivers may improve compatibility or cause crashes.
            
            4. Resolution/render scale: lower settings can reduce graphics load but cannot fix an unsupported game.
            
            5. Orientation: Automatic follows rotation; Portrait/Landscape lock the library and settings. Gameplay orientation is separate.
            
            6. Updates: use the official in-app update mechanism; avoid untrusted APKs.
            
            7. Game failure: record the game title, package type, error and last completed stage. Never share signing keys, licenses or private data.
            
            Note: this emulator is experimental. Package inspection and successful builds do not establish retail game compatibility.
        """.trimIndent()
        AlertDialog.Builder(this)
            .setTitle(title)
            .setMessage(guide)
            .setPositiveButton(tr("OK"), null)
            .show()
    }

    private fun showAbout() {
        val version = runCatching {
            packageManager.getPackageInfo(packageName, 0).versionName ?: "Unknown"
        }.getOrDefault("Unknown")
        val changelog = listOf(
            "Launcher interface",
            "Language and accent color preferences",
            "App updates with package integrity verification",
            "Ongoing emulator engine and compatibility improvements",
        ).joinToString("\n") { "• " + tr(it) }
        val message = tr("App name: ") + "PS5 Game Hub\n" +
            tr("Version: ") + version + "\n\n" +
            tr("Changelog") + "\n" + changelog
        AlertDialog.Builder(this)
            .setTitle(tr("About PS5 Game Hub"))
            .setMessage(message)
            .setPositiveButton(tr("OK"), null)
            .show()
    }

    private fun toggleButton(label: String, checked: Boolean, onChange: (Boolean) -> Unit): View =
        android.widget.CheckBox(this).apply {
            text = label
            textSize = 15f
            setTextColor(Color.WHITE)
            isChecked = checked
            setOnCheckedChangeListener { _, value -> onChange(value) }
        }

    private fun actionButton(label: String, action: () -> Unit) = Button(this).apply {
        text = label
        backgroundTintList = ColorStateList.valueOf(accent)
        setOnClickListener { action() }
    }

    private fun section(value: String) = text(value, 18f, true).apply {
        setPadding(0, dp(18), 0, dp(5))
    }

    private fun text(value: String, size: Float, bold: Boolean) = TextView(this).apply {
        text = value
        textSize = size
        setTextColor(Color.WHITE)
        if (bold) setTypeface(typeface, android.graphics.Typeface.BOLD)
        setPadding(0, dp(5), 0, dp(5))
    }



    private fun dp(value: Int) = (value * resources.displayMetrics.density).toInt()
}
