package com.kytyps5.android
import org.junit.Assert.*
import org.junit.Test

class LauncherHelpLayoutTest {
    @Test fun smallAndWideWindowsKeepLibraryAndControlsReachable() {
        val l=LauncherLayoutPolicy.Page.LIBRARY
        val c=LauncherLayoutPolicy.Page.CONTROLS
        assertEquals(LauncherLayoutPolicy.Layout(false,true,false),LauncherLayoutPolicy.choose(320,1f,l))
        assertEquals(LauncherLayoutPolicy.Layout(false,false,true),LauncherLayoutPolicy.choose(320,1f,c))
        assertEquals(LauncherLayoutPolicy.Layout(false,true,false),LauncherLayoutPolicy.choose(640,1f,l))
        assertEquals(LauncherLayoutPolicy.Layout(true,true,true),LauncherLayoutPolicy.choose(760,1f,l))
        assertEquals(LauncherLayoutPolicy.Layout(false,true,false),LauncherLayoutPolicy.choose(760,1.5f,l))
        assertEquals(1,LauncherLayoutPolicy.messageLines(180,1f))
        assertEquals(3,LauncherLayoutPolicy.messageLines(350,1f))
        assertEquals(1,LauncherLayoutPolicy.paletteColumns(280,2f))
    }
    @Test fun eachActualSettingHasArabicAndEnglishOfflineHelp() {
        val all=LauncherHelpCatalog.search("",true)
        assertEquals(LauncherHelpCatalog.Topic.entries.toSet(),all.map{it.topic}.toSet())
        all.forEach { e ->
            assertTrue(e.titleEn.isNotBlank()&&e.bodyEn.isNotBlank())
            assertTrue(e.titleAr.any{it in '\u0600'..'\u06ff'}&&e.bodyAr.any{it in '\u0600'..'\u06ff'})
        }
        assertTrue(LauncherHelpCatalog.search("دقة",true).any{it.topic==LauncherHelpCatalog.Topic.RESOLUTION})
        assertTrue(LauncherHelpCatalog.search("GPU driver",true).any{it.topic==LauncherHelpCatalog.Topic.GPU_DRIVER})
        assertTrue(LauncherHelpCatalog.search("اتجاه الشاشة",true).any{it.topic==LauncherHelpCatalog.Topic.ORIENTATION})
        assertTrue(LauncherHelpCatalog.entry(LauncherHelpCatalog.Topic.ORIENTATION).bodyEn.contains("Gameplay orientation is separate"))
        assertTrue(LauncherHelpCatalog.search("unrelated_zzx_928",false).isEmpty())
    }
    @Test fun helpDoesNotPromiseUnsupportedGameOperationOrAutomaticSharing() {
        assertTrue(LauncherHelpCatalog.entry(LauncherHelpCatalog.Topic.FORMATS).bodyEn.contains("unsupported"))
        assertTrue(LauncherHelpCatalog.entry(LauncherHelpCatalog.Topic.DIAGNOSTICS).bodyEn.contains("not full game-engine logs"))
        assertTrue(LauncherHelpCatalog.entry(LauncherHelpCatalog.Topic.DIAGNOSTICS).bodyEn.contains("nothing is sent automatically"))
        assertTrue(LauncherHelpCatalog.entry(LauncherHelpCatalog.Topic.TURBO).bodyEn.contains("heat"))
    }
}
