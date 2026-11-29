package com.kytyps5.android.library

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class PkgDirectMountAssessmentTest {
    @Test
    fun supportsDirectMountOnlyWhenEveryReadinessGatePasses() {
        val ready = OuterPfsInspectionSummary(
            state = OuterPfsInspectionState.MAPPED,
            krakenBlockCount = 0,
            firstPayloadReadable = true,
            innerPfsFilesUncompressed = true,
            innerPfsEbootReadable = true,
        )
        assertTrue(ready.supportsDirectMount)
    }

    @Test
    fun rejectsRetailOrUnmappedPackages() {
        val retail = OuterPfsInspectionSummary(
            state = OuterPfsInspectionState.NOT_SUPPORTED,
            firstPayloadReadable = true,
            innerPfsFilesUncompressed = true,
            innerPfsEbootReadable = true,
        )
        assertFalse(retail.supportsDirectMount)
    }

    @Test
    fun rejectsKrakenCompressedPackages() {
        val kraken = OuterPfsInspectionSummary(
            state = OuterPfsInspectionState.MAPPED,
            krakenBlockCount = 1,
            firstPayloadReadable = true,
            innerPfsFilesUncompressed = true,
            innerPfsEbootReadable = true,
        )
        assertFalse(kraken.supportsDirectMount)
    }

    @Test
    fun rejectsPfsCompressedFilesOrUnreadableExecutable() {
        val pfsCompressed = OuterPfsInspectionSummary(
            state = OuterPfsInspectionState.MAPPED,
            firstPayloadReadable = true,
            innerPfsFilesUncompressed = false,
            innerPfsEbootReadable = true,
        )
        val unreadableEboot = pfsCompressed.copy(
            innerPfsFilesUncompressed = true,
            innerPfsEbootReadable = false,
        )
        assertFalse(pfsCompressed.supportsDirectMount)
        assertFalse(unreadableEboot.supportsDirectMount)
    }
}
