package com.kytyps5.android
import com.kytyps5.android.diagnostics.PackageProbeOutcome
import java.io.File
import java.io.FileOutputStream
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.time.Instant
import java.util.Locale

internal class DiagnosticFileStore(private val folder: File) {
    companion object {
        private val monitor=Any()
        private val stages=setOf("native_library_missing","native_libraries_loaded","native_library_link_error","activity_create","native_library_load_failed","sdl_activity_created","activity_resumed","activity_paused")
        const val LIMIT=64*1024L
        private val names=listOf("latest.txt","previous.txt","package-probe.txt")
        private val shareName=Regex("share-[a-f0-9]{64}[.]txt")
        fun kind(path:String?):String {
            val ext=path?.substringAfterLast('/')?.substringAfterLast('\\')?.substringAfterLast('.', "")?.lowercase(Locale.ROOT)
            return if(ext in setOf("pkg","fpkg","zar","exfat","img")) ext!! else "folder_or_unknown"
        }
    }
    private fun valid(f:File)=!Files.isSymbolicLink(folder.toPath())&&!Files.isSymbolicLink(f.toPath())&&f.isFile&&f.length() in 1..LIMIT
    private fun put(name:String,body:String) {
        require((name in names || shareName.matches(name)) && body.toByteArray().size.toLong()<=LIMIT)
        check(folder.isDirectory||folder.mkdirs());check(!Files.isSymbolicLink(folder.toPath()))
        val dst=File(folder,name);val tmp=File.createTempFile("diagnostic-",".tmp",folder)
        try {
            FileOutputStream(tmp).use{it.write(body.toByteArray(Charsets.UTF_8));it.fd.sync()}
            Files.move(tmp.toPath(),dst.toPath(),StandardCopyOption.REPLACE_EXISTING,StandardCopyOption.ATOMIC_MOVE)
        } finally { if(tmp.exists())tmp.delete() }
    }
    fun start(kind:String,code:Long,sdk:Int) = synchronized(monitor) {
        val safe=kind.takeIf{it in setOf("pkg","fpkg","zar","exfat","img","folder_or_unknown")} ?: "folder_or_unknown"
        val current=File(folder,"latest.txt")
        if(valid(current)) put("previous.txt",current.readText())
        put("latest.txt","PS5 Game Hub fixed-field diagnostic v2\nStarted UTC: ${Instant.now()}\nContainer: $safe\nInstalled build: $code\nAndroid SDK: $sdk\nAndroid lifecycle only; native game operation not verified.\n")
    }
    fun event(stage:String) = synchronized(monitor) {
        if(stage !in stages)return@synchronized
        val f=File(folder,"latest.txt");if(!valid(f))return@synchronized
        val existing=f.readText();if(!existing.startsWith("PS5 Game Hub fixed-field diagnostic v2\n"))return@synchronized
        val line="${Instant.now()} $stage\n";if(existing.toByteArray().size+line.toByteArray().size<=LIMIT)put("latest.txt",existing+line)
    }
    fun packageProbe(kind:String,outcome:PackageProbeOutcome,code:Long,sdk:Int)=synchronized(monitor) {
        val type=kind.takeIf{it=="pkg"||it=="fpkg"} ?: "unknown"
        put("package-probe.txt","PS5 Game Hub fixed-field diagnostic v2\nInspection UTC: ${Instant.now()}\nContainer: $type\nInstalled build: $code\nAndroid SDK: $sdk\nPreflight: ${outcome.name}\n${outcome.explanation}\nNo game boot claimed.\n")
    }
    fun files():List<File> = synchronized(monitor){names.map{File(folder,it)}.filter(::valid)}
    fun preview(name:String):String? = synchronized(monitor) {
        if(name !in names)return@synchronized null
        val f=File(folder,name);if(!valid(f))return@synchronized null
        // Legacy reports can contain user-provided file names. Do not export them automatically.
        f.readText().takeIf{it.startsWith("PS5 Game Hub fixed-field diagnostic v2\n")}
    }
    fun export(name:String,expected:String):File?=synchronized(monitor) {
        if(preview(name)!=expected)return@synchronized null
        val hash=java.security.MessageDigest.getInstance("SHA-256").digest(expected.toByteArray(Charsets.UTF_8)).joinToString(""){"%02x".format(it)}
        val snapshot=File(folder,"share-$hash.txt")
        if(!valid(snapshot)||snapshot.readText()!=expected)put(snapshot.name,expected)
        // Keep at most eight generated share snapshots, never touch game files.
        folder.listFiles()?.filter{shareName.matches(it.name)&&it!=snapshot}?.sortedByDescending{it.lastModified()}?.drop(7)?.forEach{it.delete()}
        snapshot
    }
    fun clear():Boolean=synchronized(monitor){ if(Files.isSymbolicLink(folder.toPath()))return@synchronized false
        (names.map{File(folder,it)} + (folder.listFiles()?.filter{shareName.matches(it.name)} ?: emptyList())).map{!it.exists()&&!Files.isSymbolicLink(it.toPath())||it.delete()}.all{it}
    }
}
