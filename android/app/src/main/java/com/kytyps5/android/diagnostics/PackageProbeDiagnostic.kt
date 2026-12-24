package com.kytyps5.android.diagnostics

/** Fixed, non-sensitive result codes only. Does not change the original package read/launch gate. */
internal enum class PackageProbeOutcome(val explanation: String) {
    NOT_CHECKED("No completed package inspection is recorded."),
    NOT_PS5("The file was not recognized as a PS5 package."),
    MALFORMED("The package header or validated bounds were invalid."),
    UNSUPPORTED_LIH("LIH is recognized but its layout is unsupported here."),
    UNSUPPORTED_RETAIL_OR_ENCRYPTED("Retail/unknown FIH variant or encrypted PFS is unsupported."),
    UNSUPPORTED_OUTER_PFS("This Debug/Homebrew outer PFS layout was not supported by the reader."),
    INVALID_OUTER_PFS("Outer PFS metadata could not be validated."),
    NAPS_NOT_RECOGNIZED("Outer files were readable but the NAPS layout was not recognized."),
    DECODER_UNAVAILABLE("The mapped package includes Kraken blocks but its optional decoder is unavailable."),
    PAYLOAD_NOT_CONFIRMED("The first mapped payload read was not confirmed."),
    INNER_FILES_NOT_CONFIRMED("Readable uncompressed inner PFS files were not confirmed."),
    EBOOT_NOT_CONFIRMED("A supported readable executable was not confirmed."),
    INCONSISTENT_RESULT("Inspection did not establish a supported direct mount."),
    PROBE_ERROR("The application did not complete the package inspection."),
    READY_READ_ONLY("Read-only virtual mount preflight passed. This is not a game boot or compatibility guarantee.")
}
internal object PackageProbeDiagnostic {
    fun classify(kind: String, fihSignedByte: Int?, pfsEncrypted: Boolean?, outerState: String,
        krakenBlocks: Int, krakenAvailable: Boolean, firstPayloadReadable: Boolean?, innerUncompressed: Boolean?,
        ebootReadable: Boolean?, supportsDirectMount: Boolean): PackageProbeOutcome {
        when(kind) {
            "NOT_PS5_PKG" -> return PackageProbeOutcome.NOT_PS5
            "MALFORMED_PS5_PKG" -> return PackageProbeOutcome.MALFORMED
            "PS5_LIH" -> return PackageProbeOutcome.UNSUPPORTED_LIH
            "PS5_FIH" -> Unit
            else -> return PackageProbeOutcome.INCONSISTENT_RESULT
        }
        if (fihSignedByte != 0x00 || pfsEncrypted == true) return PackageProbeOutcome.UNSUPPORTED_RETAIL_OR_ENCRYPTED
        when(outerState) {
            "NOT_SUPPORTED" -> return PackageProbeOutcome.UNSUPPORTED_OUTER_PFS
            "INVALID_OUTER_PFS" -> return PackageProbeOutcome.INVALID_OUTER_PFS
            "NAPS_NOT_RECOGNIZED" -> return PackageProbeOutcome.NAPS_NOT_RECOGNIZED
            "MAPPED" -> Unit
            else -> return PackageProbeOutcome.INCONSISTENT_RESULT
        }
        if (krakenBlocks < 0) return PackageProbeOutcome.INCONSISTENT_RESULT
        if (krakenBlocks > 0 && !krakenAvailable) return PackageProbeOutcome.DECODER_UNAVAILABLE
        if (firstPayloadReadable != true) return PackageProbeOutcome.PAYLOAD_NOT_CONFIRMED
        if (innerUncompressed != true) return PackageProbeOutcome.INNER_FILES_NOT_CONFIRMED
        if (ebootReadable != true) return PackageProbeOutcome.EBOOT_NOT_CONFIRMED
        return if (supportsDirectMount) PackageProbeOutcome.READY_READ_ONLY else PackageProbeOutcome.INCONSISTENT_RESULT
    }
}
