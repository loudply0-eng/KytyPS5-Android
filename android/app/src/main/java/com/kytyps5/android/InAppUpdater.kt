package com.kytyps5.android

import android.app.Activity
import android.app.AlertDialog
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Color
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import android.view.View
import android.widget.Button
import android.widget.LinearLayout
import android.widget.ProgressBar
import android.widget.TextView
import androidx.core.content.FileProvider
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.security.MessageDigest
import kotlin.concurrent.thread

/**
 * In-app updater for the unified PS5 Game Hub / KytyPS5 application.
 * Modified from the project's earlier updater implementation on 2026-11-24.
 * Android's system installer always remains responsible for final user approval.
 */
internal class InAppUpdater(
    private val activity: Activity,
    savedInstanceState: Bundle?,
) {
    private lateinit var status: TextView
    private lateinit var updateButton: Button
    private lateinit var progress: ProgressBar
    private data class PendingUpdate(val file: File, val sha256: String, val versionName: String)
    private var pendingInstall: PendingUpdate? = savedInstanceState?.let { state ->
        val name = state.getString(STATE_PENDING_INSTALL_FILE)
        val digest = state.getString(STATE_PENDING_INSTALL_SHA256)
        val version = state.getString(STATE_PENDING_INSTALL_VERSION)
        if (name == UPDATE_APK_FILE && digest != null && UpdatePolicy.validDigest(digest) &&
            version != null && UpdatePolicy.parseVersion(version) != null) {
            File(File(activity.cacheDir, UPDATE_DIRECTORY), name).takeIf(File::isFile)
                ?.let { PendingUpdate(it, digest, version) }
        } else null
    }

    private fun ui(english: String, arabic: String): String {
        val language = LauncherSettings(activity).language
        return when {
            english.startsWith("Update available — ") ->
                LauncherI18n.translate("Update available: ", language) + english.removePrefix("Update available — ")
            else -> LauncherI18n.translate(english, language)
        }
    }

    private fun localizeStatus(value: String): String {
        val language = LauncherSettings(activity).language
        return when {
            value.startsWith("Installed version: ") ->
                LauncherI18n.translate("Installed version: ", language) + value.removePrefix("Installed version: ")
            value.startsWith("Update available: ") ->
                LauncherI18n.translate("Update available: ", language) + value.removePrefix("Update available: ")
            value.startsWith("You are using the latest version (") ->
                LauncherI18n.translate("You are using the latest version", language) +
                    value.substringAfter("You are using the latest version")
            else -> LauncherI18n.translate(value, language)
        }
    }

    fun buildPanel(): View {
        val language = LauncherSettings(activity).language
        val panel = LinearLayout(activity).apply {
            orientation = LinearLayout.VERTICAL
            layoutDirection = if (LauncherI18n.isRtl(language)) View.LAYOUT_DIRECTION_RTL else View.LAYOUT_DIRECTION_LTR
            setPadding(0, 20, 0, 12)
        }
        panel.addView(TextView(activity).apply {
            text = ui("APP UPDATES", "تحديثات التطبيق")
            textSize = 17f
            setTextColor(Color.WHITE)
            setTypeface(typeface, android.graphics.Typeface.BOLD)
        })
        status = TextView(activity).apply {
            text = localizeStatus("Installed version: ${installedVersionName()}")
            textSize = 13f
            setTextColor(Color.WHITE)
            setPadding(0, 8, 0, 8)
        }
        panel.addView(status)
        progress = ProgressBar(activity).apply {
            visibility = View.GONE
            isIndeterminate = true
            indeterminateTintList = android.content.res.ColorStateList.valueOf(LauncherSettings(activity).accentColor)
        }
        panel.addView(progress)
        updateButton = Button(activity).apply {
            text = ui("Check for updates", "التحقق من التحديثات")
            setTextColor(Color.WHITE)
            backgroundTintList = android.content.res.ColorStateList.valueOf(LauncherSettings(activity).accentColor)
            setOnClickListener { checkForUpdates() }
        }
        panel.addView(updateButton)
        panel.addView(TextView(activity).apply {
            text = ui("Stable updates are checked from the official project releases. Downloads are verified before the Android installer opens; your approval is required to install.", "يتم التحقق من التحديثات المستقرة عبر الإصدارات الرسمية للمشروع. يُفحص الملف قبل فتح مُثبّت أندرويد، وتبقى موافقتك مطلوبة لإكمال التثبيت.")
            textSize = 12f
            setTextColor(Color.LTGRAY)
            alpha = 0.75f
            setPadding(0, 6, 0, 0)
        })
        return panel
    }

    fun checkOnLaunch() {
        val preferences = LauncherSettings(activity)
        if (!preferences.autoUpdatesEnabled) return
        val now = System.currentTimeMillis()
        if (!UpdatePolicy.shouldRunAutomaticCheck(
                preferences.lastAutoUpdateSuccessAtMillis,
                preferences.lastAutoUpdateAttemptAtMillis,
                now,
            )
        ) return
        checkForUpdates(automatic = true)
    }

    fun onSaveInstanceState(outState: Bundle) {
        pendingInstall?.takeIf { it.file.isFile }?.let {
            outState.putString(STATE_PENDING_INSTALL_FILE, UPDATE_APK_FILE)
            outState.putString(STATE_PENDING_INSTALL_SHA256, it.sha256)
            outState.putString(STATE_PENDING_INSTALL_VERSION, it.versionName)
        }
    }

    fun onResume() {
        val pending = pendingInstall ?: return
        if (Build.VERSION.SDK_INT < 26 || activity.packageManager.canRequestPackageInstalls()) {
            pendingInstall = null
            verifyCachedAndOpen(pending)
        }
    }

    private fun checkForUpdates(automatic: Boolean = false) {
        if (automatic) {
            LauncherSettings(activity).lastAutoUpdateAttemptAtMillis = System.currentTimeMillis()
        }
        setBusy(true, "Checking the latest stable release…")
        thread {
            try {
                val release = getJson(RELEASES_API)
                if (release.optBoolean("draft") || release.optBoolean("prerelease")) {
                    throw IllegalStateException("The latest release is not a stable published release.")
                }
                val tag = release.optString("tag_name")
                val latestVersion = UpdatePolicy.parseVersion(tag)
                    ?: throw IllegalStateException("Release tag is not a valid stable version: $tag")
                val currentVersion = UpdatePolicy.parseVersion(installedVersionName())
                    ?: throw IllegalStateException("Installed app version is invalid.")
                if (UpdatePolicy.compareVersions(latestVersion, currentVersion) <= 0) {
                    // Only automatic checks update the automatic-check success schedule.
                    if (automatic) {
                        LauncherSettings(activity).lastAutoUpdateSuccessAtMillis = System.currentTimeMillis()
                    }
                    activity.runOnUiThread {
                        setBusy(false, "You are using the latest version (${installedVersionName()}).")
                    }
                    return@thread
                }

                val assets = release.optJSONArray("assets")
                    ?: throw IllegalStateException("Release has no assets.")
                val apkAssets = (0 until assets.length())
                    .map { assets.getJSONObject(it) }
                    .filter { it.optString("name").endsWith(".apk", ignoreCase = true) }
                if (apkAssets.size != 1) {
                    throw IllegalStateException("Release must contain exactly one APK asset; update blocked.")
                }
                val asset = apkAssets.single()
                val digest = asset.optString("digest")
                if (!digest.matches(Regex("^sha256:[0-9a-fA-F]{64}$"))) {
                    throw IllegalStateException("Release APK has no valid SHA-256 digest. Update blocked.")
                }
                val downloadUrl = asset.optString("browser_download_url")
                if (UpdatePolicy.trustedDownloadUrl(downloadUrl)?.host != "github.com") {
                    throw SecurityException("APK URL is not an approved secure release URL.")
                }
                val notes = release.optString("body").take(2500)
                if (automatic) {
                    // Auto-checks download verified updates without an extra in-app confirmation.
                    // Android's package installer still requires the user's final approval.
                    activity.runOnUiThread {
                        downloadAndInstall(downloadUrl, digest.removePrefix("sha256:"), tag, automatic = true)
                    }
                    return@thread
                }
                activity.runOnUiThread {
                    setBusy(false, "Update available: $tag")
                    AlertDialog.Builder(activity)
                        .setTitle(ui("Update available — $tag", "يتوفر تحديث — $tag"))
                        .setMessage(
                            LauncherI18n.translate("Current version: ", LauncherSettings(activity).language) +
                                installedVersionName() + "\n" +
                                LauncherI18n.translate("New version: ", LauncherSettings(activity).language) +
                                tag + "\n\n" + notes + "\n\n" +
                                LauncherI18n.translate(
                                    "The APK will be downloaded and checked before the Android installer opens.",
                                    LauncherSettings(activity).language,
                                )
                        )
                        .setNegativeButton(ui("Later", "لاحقاً"), null)
                        .setPositiveButton(ui("Download and install", "تنزيل وتثبيت")) { _, _ ->
                            downloadAndInstall(downloadUrl, digest.removePrefix("sha256:"), tag)
                        }
                        .show()
                }
            } catch (error: Exception) {
                activity.runOnUiThread {
                    setBusy(false, UpdateErrorMessages.CHECK_FAILED)
                }
            }
        }
    }

    private fun downloadAndInstall(
        downloadUrl: String,
        expectedSha256: String,
        expectedVersionName: String,
        automatic: Boolean = false,
    ) {
        setBusy(true, "Downloading update…")
        thread {
            var temp: File? = null
            var connection: HttpURLConnection? = null
            try {
                val updateDirectory = File(activity.cacheDir, UPDATE_DIRECTORY)
                if (!updateDirectory.exists() && !updateDirectory.mkdirs()) {
                    throw IllegalStateException("Cannot create the private update cache.")
                }
                val activeConnection = openVerifiedDownloadConnection(downloadUrl)
                connection = activeConnection
                val length = activeConnection.contentLengthLong
                if (length <= 0L || length > MAX_APK_BYTES) {
                    throw IllegalStateException("APK size is missing or exceeds the safety limit.")
                }
                temp = File(updateDirectory, UPDATE_TEMP_FILE)
                val digest = MessageDigest.getInstance("SHA-256")
                var total = 0L
                activeConnection.inputStream.use { input ->
                    FileOutputStream(temp).use { output ->
                        val buffer = ByteArray(64 * 1024)
                        while (true) {
                            val count = input.read(buffer)
                            if (count < 0) break
                            total += count
                            if (total > MAX_APK_BYTES) {
                                throw IllegalStateException("APK exceeds the safety limit.")
                            }
                            digest.update(buffer, 0, count)
                            output.write(buffer, 0, count)
                        }
                        output.fd.sync()
                    }
                }
                val actual = digest.digest().joinToString("") { "%02x".format(it) }
                if (total != length) {
                    throw IllegalStateException("Downloaded APK size does not match the server response.")
                }
                if (!actual.equals(expectedSha256, ignoreCase = true)) {
                    throw SecurityException("APK SHA-256 mismatch. The downloaded update was rejected.")
                }

                verifyArchive(temp, expectedVersionName)

                val apkFile = File(updateDirectory, UPDATE_APK_FILE)
                if (apkFile.exists() && !apkFile.delete()) {
                    throw IllegalStateException("Cannot replace cached update.")
                }
                if (!temp.renameTo(apkFile)) throw IllegalStateException("Cannot finalize downloaded APK.")
                temp = null
                // A verified automatic download is a successful check. Do not repeatedly
                // reopen the installer every 30 minutes if the user chooses not to install yet.
                if (automatic) {
                    LauncherSettings(activity).lastAutoUpdateSuccessAtMillis = System.currentTimeMillis()
                }

                activity.runOnUiThread {
                    setBusy(false, "Download verified. Preparing Android installer…")
                    if (Build.VERSION.SDK_INT >= 26 &&
                        !activity.packageManager.canRequestPackageInstalls()
                    ) {
                        pendingInstall = PendingUpdate(apkFile, expectedSha256, expectedVersionName)
                        AlertDialog.Builder(activity)
                            .setTitle(ui("Allow app updates", "السماح بتحديث التطبيق"))
                            .setMessage(
                                ui("Android needs permission to install updates initiated by this app. Enable it on the next screen, then return here.", "يحتاج أندرويد إلى إذن لتثبيت التحديثات التي يبدأها هذا التطبيق. فعّل الإذن في الشاشة التالية ثم ارجع إلى هنا.")
                            )
                            .setPositiveButton(ui("Open settings", "فتح الإعدادات")) { _, _ ->
                                activity.startActivity(
                                    Intent(
                                        Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                                        Uri.parse("package:${activity.packageName}")
                                    )
                                )
                            }
                            .setNegativeButton(ui("Cancel", "إلغاء")) { _, _ ->
                                pendingInstall = null
                            }
                            .setOnCancelListener {
                                pendingInstall = null
                            }
                            .show()
                    } else {
                        verifyCachedAndOpen(PendingUpdate(apkFile, expectedSha256, expectedVersionName))
                    }
                }
            } catch (error: Exception) {
                temp?.delete()
                activity.runOnUiThread {
                    setBusy(false, UpdateErrorMessages.DOWNLOAD_FAILED)
                }
            } finally {
                connection?.disconnect()
            }
        }
    }

    private fun openVerifiedDownloadConnection(address: String): HttpURLConnection {
        var current = UpdatePolicy.trustedDownloadUrl(address)
            ?: throw SecurityException("APK URL is not on the trusted secure-download list.")
        repeat(MAX_REDIRECTS + 1) { hop ->
            val connection = (current.openConnection() as HttpURLConnection).apply {
                requestMethod = "GET"
                connectTimeout = 15000
                readTimeout = 30000
                instanceFollowRedirects = false
                setRequestProperty("User-Agent", "PS5-Game-Hub-Android")
                setRequestProperty("Accept", "application/octet-stream")
            }
            val response = try {
                connection.responseCode
            } catch (error: Exception) {
                connection.disconnect()
                throw error
            }
            if (response in 300..399) {
                val location = connection.getHeaderField("Location")
                connection.disconnect()
                if (location.isNullOrBlank() || hop == MAX_REDIRECTS) {
                    throw SecurityException("APK download exceeded the redirect limit or omitted Location.")
                }
                current = UpdatePolicy.resolveTrustedRedirect(current, location)
                    ?: throw SecurityException("APK redirect is not on the trusted secure-download list.")
            } else {
                if (response !in 200..299) {
                    connection.disconnect()
                    throw IllegalStateException("Download server returned HTTP $response.")
                }
                return connection
            }
        }
        throw SecurityException("APK download redirect limit exceeded.")
    }

    private fun verifyArchive(file: File, expectedVersionName: String) {
        val manager = activity.packageManager
        @Suppress("DEPRECATION")
        val archive = manager.getPackageArchiveInfo(file.absolutePath, PackageManager.GET_SIGNING_CERTIFICATES)
            ?: throw SecurityException("Downloaded file is not a readable Android APK.")
        @Suppress("DEPRECATION")
        val installed = manager.getPackageInfo(activity.packageName, PackageManager.GET_SIGNING_CERTIFICATES)
        if (archive.packageName != activity.packageName || !UpdatePolicy.validVersionUpgrade(
                archive.versionName.orEmpty(), expectedVersionName, installed.versionName.orEmpty(),
                archive.longVersionCode, installed.longVersionCode,
            )) throw SecurityException("APK package/version does not match the approved upgrade.")
        fun signerDigests(info: android.content.pm.PackageInfo): List<String> =
            info.signingInfo?.apkContentsSigners?.map { signature ->
                MessageDigest.getInstance("SHA-256").digest(signature.toByteArray()).joinToString("") { "%02x".format(it) }
            }.orEmpty()
        if (!UpdatePolicy.sameOriginalSigner(signerDigests(installed), signerDigests(archive))) {
            throw SecurityException("APK signing certificate does not match the installed application.")
        }
    }

    private fun verifyCachedAndOpen(update: PendingUpdate) {
        setBusy(true, "Downloading update…")
        thread {
            try {
                if (!UpdatePolicy.matchesCachedDigest(update.file, update.sha256, MAX_APK_BYTES)) {
                    throw SecurityException("Cached update verification failed.")
                }
                verifyArchive(update.file, update.versionName)
                activity.runOnUiThread {
                    if (activity.isFinishing || activity.isDestroyed) return@runOnUiThread
                    setBusy(false, "Download verified. Preparing Android installer…")
                    openSystemInstaller(update.file)
                }
            } catch (_: Exception) {
                activity.runOnUiThread { setBusy(false, UpdateErrorMessages.DOWNLOAD_FAILED) }
            }
        }
    }

    private fun openSystemInstaller(apkFile: File) {
        try {
            val contentUri = FileProvider.getUriForFile(
                activity, "${activity.packageName}.fileprovider", apkFile
            )
            val intent = Intent(Intent.ACTION_VIEW).apply {
                setDataAndType(contentUri, "application/vnd.android.package-archive")
                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }
            activity.startActivity(intent)
            if (::status.isInitialized) {
                status.text = localizeStatus("Verified update handed to Android installer. Approve it to complete installation.")
            }
        } catch (error: Exception) {
            if (::status.isInitialized) {
                status.text = localizeStatus(UpdateErrorMessages.INSTALLER_FAILED)
            }
        }
    }

    private fun getJson(address: String): JSONObject {
        val requested = URL(address)
        if (requested.protocol != "https" || requested.host != "api.github.com" ||
            requested.userInfo != null || requested.port !in setOf(-1, 443)
        ) {
            throw SecurityException("Update service address is not trusted.")
        }
        val connection = (requested.openConnection() as HttpURLConnection).apply {
            requestMethod = "GET"
            connectTimeout = 12000
            readTimeout = 12000
            instanceFollowRedirects = false
            setRequestProperty("Accept", "application/vnd.github+json")
            setRequestProperty("User-Agent", "PS5-Game-Hub-Android")
        }
        try {
            val response = connection.responseCode
            if (response == 404) {
                throw IllegalStateException("No official app release has been published yet.")
            }
            if (response !in 200..299) {
                throw IllegalStateException("Update service returned HTTP $response.")
            }
            val body = connection.inputStream.use { input ->
                val output = java.io.ByteArrayOutputStream()
                val buffer = ByteArray(8192)
                var total = 0
                while (true) {
                    val count = input.read(buffer)
                    if (count < 0) break
                    total += count
                    if (total > 2 * 1024 * 1024) {
                        throw IllegalStateException("Update metadata exceeds the size limit.")
                    }
                    output.write(buffer, 0, count)
                }
                output.toString(Charsets.UTF_8.name())
            }
            return JSONObject(body)
        } finally {
            connection.disconnect()
        }
    }

    private fun installedVersionName(): String =
        activity.packageManager.getPackageInfo(activity.packageName, 0).versionName ?: "0.0.0"

    private fun setBusy(busy: Boolean, message: String) {
        if (!::status.isInitialized || !::updateButton.isInitialized || !::progress.isInitialized) return
        updateButton.isEnabled = !busy
        progress.visibility = if (busy) View.VISIBLE else View.GONE
        status.text = localizeStatus(message)
    }

    private companion object {
        const val MAX_APK_BYTES = 700L * 1024L * 1024L
        const val MAX_REDIRECTS = 5
        const val UPDATE_DIRECTORY = "update"
        const val UPDATE_TEMP_FILE = "app-update.apk.part"
        const val UPDATE_APK_FILE = "app-update.apk"
        const val STATE_PENDING_INSTALL_FILE = "pending_install_file"
        const val STATE_PENDING_INSTALL_SHA256 = "pending_install_sha256"
        const val STATE_PENDING_INSTALL_VERSION = "pending_install_version"
        const val RELEASES_API =
            "https://api.github.com/repos/loudply0-eng/PS5-Game-Hub-Android/releases/latest"
    }
}
