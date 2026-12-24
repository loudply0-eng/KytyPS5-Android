package com.kytyps5.android

import java.util.Locale

/** Offline descriptions of options actually present in the original launcher. No speculative features. */
internal object LauncherHelpCatalog {
    enum class Topic { START, STORAGE, FORMATS, RESOLUTION, RENDER_SCALE, GPU_DRIVER, HUD, TOUCH, TURBO,
        GAME_OVERRIDES, PRESETS, ENVIRONMENT, CONTROLLER_RESET, UPDATES, LANGUAGE, ORIENTATION, ACCENT, DIAGNOSTICS, ABOUT }
    data class Entry(val topic: Topic, val titleEn: String, val titleAr: String, val bodyEn: String, val bodyAr: String) {
        fun title(arabic: Boolean)=if(arabic) titleAr else titleEn
        fun body(arabic: Boolean)=if(arabic) bodyAr else bodyEn
    }
    private val entries = listOf(
        Entry(Topic.START,"Start here","ابدأ من هنا",
            "Open Setup & controls, grant storage access only if needed, choose your games folder and rescan. Open Game library to select a recognized game. Long-press a game or use its settings button to set per-game options. Recognition is not a guarantee of playability.",
            "افتح الإعداد والتحكم، واسمح بالوصول إلى التخزين عند الحاجة، ثم اختر مجلد ألعابك وأعد الفحص. افتح مكتبة الألعاب واختر لعبة معروفة. اضغط مطولاً على اللعبة أو على زر إعداداتها لتخصيصها. التعرّف على اللعبة لا يعني ضمان تشغيلها."),
        Entry(Topic.STORAGE,"Games folder and storage","مجلد الألعاب والتخزين",
            "Choose a folder on device storage or an SD card. The usual default is KytyPS5/games. Rescan after adding files. Storage access lets the launcher find your games; it does not install or delete them. Pick a different folder again to change this setting.",
            "اختر مجلداً في ذاكرة الجهاز أو بطاقة SD. المجلد الافتراضي عادة KytyPS5/games. أعد الفحص بعد إضافة ملفات. إذن التخزين يسمح للبرنامج بالعثور على ألعابك ولا يثبّتها أو يحذفها. لتغيير المجلد اختر مجلداً آخر."),
        Entry(Topic.FORMATS,"Game formats","صيغ الألعاب",
            "The library can recognize extracted folders, ZArchive, exFAT images and recognized PS5 PKG/FPKG. Direct package launch requires a supported readable layout and native preflight; unsupported encryption/compression or executable formats may prevent launch. Use only games you are authorized to use.",
            "تتعرف المكتبة على المجلدات المستخرجة وZArchive وصور exFAT وبعض ملفات PS5 بصيغة PKG/FPKG. التشغيل المباشر يتطلب بنية مقروءة ومدعومة واجتياز الفحص قبل التشغيل. قد تمنع الصيغ المشفرة أو المضغوطة غير المدعومة التشغيل. استخدم الملفات التي يحق لك استخدامها فقط."),
        Entry(Topic.RESOLUTION,"Output resolution","دقة العرض",
            "720p is the default; 1080p requests a larger output frame. Higher resolution can increase GPU load and memory use. If a game is slow, select 720p. A per-game setting can override the global choice.",
            "الدقة الافتراضية 720p. دقة 1080p تطلب إطار عرض أكبر وقد تزيد ضغط المعالج الرسومي واستهلاك الذاكرة. إذا كانت اللعبة بطيئة اختر 720p. يمكن لإعداد اللعبة تجاوز الإعداد العام."),
        Entry(Topic.RENDER_SCALE,"Render scale","مقياس التصيير الداخلي",
            "Native is the default. 75% or 50% reduces frame-sized render targets, which may improve performance at the expense of sharpness. Choose Native to reset. It is separate from output resolution.",
            "الافتراضي هو Native (الدقة الداخلية الأصلية). يقلل 75% أو 50% حجم أهداف التصيير وقد يحسن الأداء على حساب وضوح الصورة. اختر Native للرجوع إلى الأصل. هذا الخيار منفصل عن دقة العرض."),
        Entry(Topic.GPU_DRIVER,"GPU driver","تعريف المعالج الرسومي",
            "The system driver is the baseline; compatible imported drivers may help some devices and cause regressions on others. Only use trusted compatible packages. Auto per-game selection depends on detected GPU support. Change back to System if a game fails; removing an imported driver does not remove games.",
            "تعريف النظام هو الأساس. قد تفيد التعاريف المستوردة المتوافقة بعض الأجهزة وقد تسبب مشاكل بأجهزة أخرى. استخدم حزماً موثوقة ومتوافقة فقط. اختيار Auto للعبة يعتمد على توافق المعالج الرسومي المكتشف. ارجع إلى تعريف النظام إذا ظهرت مشكلة. حذف تعريف مستورد لا يحذف الألعاب."),
        Entry(Topic.HUD,"Performance HUD","مؤشرات الأداء",
            "Off by default. Shows the available performance overlay during play; it does not increase speed or prove a game started. Turn it off if you prefer a clean display.",
            "مطفي افتراضياً. يعرض مؤشرات الأداء المتاحة أثناء اللعب، ولا يزيد السرعة أو يثبت أن اللعبة اشتغلت. أطفئه إذا أردت شاشة خالية من المؤشرات."),
        Entry(Topic.TOUCH,"Touch controls","أزرار اللمس",
            "On by default. Shows the on-screen controller when supported; it can be hidden with a connected gamepad. Turn off to hide or follow the global choice per game.",
            "مفعلة افتراضياً. تعرض أزرار التحكم على الشاشة عند دعمها وقد تختفي عند توصيل يد تحكم. أطفئها لإخفائها أو اجعل إعداد اللعبة يتبع الإعداد العام."),
        Entry(Topic.TURBO,"Maximum GPU clock","أقصى تردد للمعالج الرسومي",
            "On by default in this launcher. Requests maximum GPU clocks when supported; may improve performance but increase battery use and heat. Does not guarantee higher frame rate. Disable if the device gets hot or unstable.",
            "مفعّل افتراضياً في هذا البرنامج. يطلب أقصى تردد للمعالج الرسومي عند توفر الدعم وقد يحسن الأداء مع زيادة الحرارة واستهلاك البطارية. لا يضمن زيادة الإطارات. أطفئه إذا ارتفعت الحرارة أو صار الجهاز غير مستقر."),
        Entry(Topic.GAME_OVERRIDES,"Per-game overrides","إعدادات كل لعبة",
            "Choose Global to inherit current common settings or choose a specific value. Save applies to this game only. Reset all clears its overrides and enabled game presets; it does not delete game files.",
            "اختر العام لتتبع الإعدادات المشتركة، أو اختر قيمة خاصة بهذه اللعبة. الحفظ يخص اللعبة وحدها. إعادة ضبط الكل تمسح التخصيصات والقوالب المفعلة لها، ولا تحذف ملفات اللعبة."),
        Entry(Topic.PRESETS,"Game presets","قوالب الألعاب",
            "Optional shipped settings for recognized game IDs. They are off until explicitly enabled. Read the preset description first; unsupported games may have no presets. Disable a preset to stop applying it.",
            "إعدادات اختيارية جاهزة لمعّرفات ألعاب محددة. لا تعمل إلا بعد تفعيلها. اقرأ وصف القالب أولاً؛ قد لا توجد قوالب لبعض الألعاب. أطفئ القالب لإيقاف تطبيقه."),
        Entry(Topic.ENVIRONMENT,"Advanced environment","متغيرات البيئة المتقدمة",
            "Advanced per-game settings for supported driver/emulator options. Leave empty unless a trusted compatibility recommendation requires a change. Incorrect values may cause poor graphics or failure. Remove entries or use Reset all to undo.",
            "إعدادات متقدمة خاصة باللعبة لخيارات التعريف والمحرك المدعومة. اتركها فارغة ما لم تحتج توصية توافق موثوقة. القيم الخاطئة قد تسبب مشاكل رسومية أو تعطل التشغيل. احذف القيم أو استخدم إعادة ضبط الكل للتراجع."),
        Entry(Topic.CONTROLLER_RESET,"Reset controller layout","استعادة ترتيب أزرار التحكم",
            "This resets only the saved controller layout for the selected game, not the game itself. It is available when a custom layout exists. The default layout will be used next time.",
            "يعيد هذا الخيار ترتيب أزرار التحكم المحفوظ للعبة المحددة فقط، وليس اللعبة نفسها. يظهر عند وجود ترتيب مخصص. سيستخدم البرنامج الترتيب الافتراضي في المرة التالية."),
        Entry(Topic.UPDATES,"App updates","تحديثات التطبيق",
            "Automatic checking is on by default. The original release channel checks stable versions, verifies the APK, and Android asks you to approve installation. Disable automatic checks or check manually whenever you want.",
            "التحقق التلقائي مفعّل افتراضياً. تبحث قناة التحديث الأصلية عن الإصدارات المستقرة وتتحقق من ملف APK ثم يطلب أندرويد موافقتك للتثبيت. يمكنك إيقاف التحقق التلقائي أو التحقق يدوياً بأي وقت."),
        Entry(Topic.LANGUAGE,"Interface language","لغة الواجهة",
            "English is the starting language. Select Arabic for right-to-left layout or another available language. This changes the interface, not the game's language. Choose English to return to default.",
            "اللغة الابتدائية الإنجليزية. اختر العربية لواجهة من اليمين إلى اليسار أو لغة أخرى متاحة. هذا الخيار يغير واجهة البرنامج وليس لغة اللعبة. اختر الإنجليزية للرجوع إلى الافتراضي."),
        Entry(Topic.ORIENTATION,"Screen orientation","اتجاه الشاشة",
            "Choose Automatic to follow device rotation, Portrait to keep the launcher vertical, or Landscape to keep it horizontal. The library and setup controls remain reachable in both. Gameplay orientation is separate and is not changed here.",
            "اختر تلقائي لمتابعة تدوير الجهاز، أو عمودي لتثبيت الواجهة عمودياً، أو أفقي لتثبيتها أفقياً. تبقى المكتبة والإعدادات متاحة في الاتجاهين. اتجاه شاشة اللعب مستقل ولا يتغير من هنا."),
        Entry(Topic.ACCENT,"Interface color","لون الواجهة",
            "Blue is the default accent. Pick a color to personalize controls. It affects appearance only, not performance. Choose Blue to reset.",
            "الأزرق هو اللون الافتراضي. اختر لوناً لتخصيص عناصر التحكم. يؤثر على المظهر فقط وليس الأداء. اختر الأزرق للرجوع إلى الافتراضي."),
        Entry(Topic.DIAGNOSTICS,"Game diagnostic reports","تقارير تشخيص الألعاب",
            "The app keeps bounded current and previous Android lifecycle reports and the latest package inspection report. These are not full game-engine logs. Review the report before choosing Share TXT; nothing is sent automatically. Delete reports only after confirmation.",
            "يحفظ البرنامج تقرير الجلسة الحالية والسابقة وتقرير آخر فحص للحزمة، بحجم محدود. هذه ليست سجلات المحرك الكاملة. راجع التقرير ثم اختر مشاركة TXT؛ لا يُرسل شيء تلقائياً. لا تحذف التقارير إلا بعد التأكيد."),
        Entry(Topic.ABOUT,"App information","معلومات التطبيق",
            "Shows the installed app version and changelog. A new version or successful build does not prove a particular game works on your phone.",
            "يعرض إصدار التطبيق المثبت وسجل التغييرات. وجود إصدار جديد أو نجاح البناء لا يثبت أن لعبة معينة تعمل على هاتفك.")
    )
    fun entry(topic: Topic): Entry = entries.single { it.topic == topic }
    private fun normalized(value: String) = value.trim().lowercase(Locale.ROOT)
        .replace('أ','ا').replace('إ','ا').replace('آ','ا')
    fun search(query: String, arabic: Boolean): List<Entry> {
        val q=normalized(query)
        if(q.isEmpty()) return entries.toList()
        return entries.filter { normalized(it.title(arabic)+" "+it.body(arabic)+" "+it.title(!arabic)).contains(q) }
    }
}
