package com.kytyps5.android
import android.content.Context
import android.os.Build
import com.kytyps5.android.diagnostics.PackageProbeOutcome
import java.io.File

/** App-owned fixed-field reports, no raw game paths or device identifiers. */
class GameDiagnosticLog(private val context: Context) {
    private val store get()=DiagnosticFileStore(File(context.filesDir,"game-diagnostics"))
    private fun code()=context.packageManager.getPackageInfo(context.packageName,0).longVersionCode
    fun start(gamePath:String?) {runCatching{store.start(DiagnosticFileStore.kind(gamePath),code(),Build.VERSION.SDK_INT)}}
    fun event(stage:String) {runCatching{store.event(stage)}}
    internal fun packageProbe(extension:String,outcome:PackageProbeOutcome) {
        runCatching{store.packageProbe(extension.lowercase(java.util.Locale.ROOT),outcome,code(),Build.VERSION.SDK_INT)}
    }
    fun latestFile():File?=files().firstOrNull{it.name=="latest.txt"}
    fun files():List<File> = runCatching{store.files()}.getOrDefault(emptyList())
    fun preview(name:String):String?=runCatching{store.preview(name)}.getOrNull()
    fun export(name:String,expected:String):File?=runCatching{store.export(name,expected)}.getOrNull()
    fun clear():Boolean=runCatching{store.clear()}.getOrDefault(false)
}
