package com.kytyps5.android

import android.content.Context
import android.os.Build
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * Crash-resilient, bounded launch diagnostics. Never writes game paths, secrets or licenses.
 * This records Android lifecycle milestones only; native engine failures require separate telemetry.
 */
class GameDiagnosticLog(private val context: Context) {
    private val folder get() = File(context.filesDir, "game-diagnostics")
    private val current get() = File(folder, "latest.txt")

    @Synchronized fun start(gamePath: String?) {
        runCatching {
            folder.mkdirs()
            if (current.isFile) {
                val previous = File(folder, "previous.txt")
                if (previous.exists()) previous.delete()
                current.renameTo(previous)
            }
            val title = gamePath?.substringAfterLast('/')?.substringAfterLast('\\')
                ?.replace(Regex("[^A-Za-z0-9._ -]"), "_")?.take(80) ?: "unknown"
            val stamp = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss.SSSZ", Locale.US).format(Date())
            current.writeText(
                "PS5 Game Hub diagnostic (Android lifecycle only)\n" +
                "Started: $stamp\nGame: $title\n" +
                "Package: ${context.packageName}\n" +
                "Device: ${Build.MANUFACTURER} ${Build.MODEL}\n" +
                "Android API: ${Build.VERSION.SDK_INT}\n" +
                "ABI: ${Build.SUPPORTED_ABIS.firstOrNull() ?: "unknown"}\n" +
                "Note: native emulator events are not yet instrumented.\n"
            )
        }
    }

    @Synchronized fun event(stage: String) {
        runCatching {
            if (!current.isFile) return
            val safe = stage.replace(Regex("[^A-Za-z0-9._ -]"), "_").take(120)
            if (current.length() > 64 * 1024) return
            val stamp = SimpleDateFormat("HH:mm:ss.SSS", Locale.US).format(Date())
            current.appendText("$stamp $safe\n")
        }
    }

    fun latestFile(): File? = current.takeIf { it.isFile && it.length() > 0 }

    @Synchronized fun clear(): Boolean = runCatching {
        val latest = File(folder, "latest.txt")
        val previous = File(folder, "previous.txt")
        (!latest.exists() || latest.delete()) && (!previous.exists() || previous.delete())
    }.getOrDefault(false)
}
