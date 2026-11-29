package com.kytyps5.android.library

import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class SelfEbootPreflightTest {
    @Test
    fun acceptsValidNativeElfHeader() {
        val elf = makeElf()
        assertTrue(SelfEbootPreflight.isSupportedEboot(elf, elf.size.toLong()))
    }

    @Test
    fun rejectsNonX8664Elf() {
        val elf = makeElf()
        put16(elf, 18, 183) // EM_AARCH64, not the guest architecture Kyty currently loads.
        assertFalse(SelfEbootPreflight.isSupportedEboot(elf, elf.size.toLong()))
    }

    @Test
    fun acceptsUncompressedSupportedSelf() {
        val self = makeSelf()
        assertTrue(SelfEbootPreflight.isSupportedEboot(self, self.size.toLong()))
    }

    @Test
    fun rejectsCompressedSelfSegments() {
        val self = makeSelf(compressedSize = 3)
        assertFalse(SelfEbootPreflight.isSupportedEboot(self, self.size.toLong()))
    }

    @Test
    fun rejectsSelfSegmentLengthThatDoesNotMatchElfProgramHeader() {
        val self = makeSelf(programFileSize = 8)
        assertFalse(SelfEbootPreflight.isSupportedEboot(self, self.size.toLong()))
    }

    @Test
    fun rejectsSelfSegmentWithMissingProgramHeaderIndex() {
        val self = makeSelf(programHeaderIndex = 1)
        assertFalse(SelfEbootPreflight.isSupportedEboot(self, self.size.toLong()))
    }

    @Test
    fun rejectsMalformedOrTruncatedSelfTables() {
        val self = makeSelf()
        put16(self, 24, 0xffff)
        assertFalse(SelfEbootPreflight.isSupportedEboot(self, self.size.toLong()))

        val truncated = makeSelf().copyOf(90)
        assertFalse(SelfEbootPreflight.isSupportedEboot(truncated, truncated.size.toLong()))
    }

    private fun makeSelf(
        compressedSize: Long = 4,
        programFileSize: Long = 4,
        programHeaderIndex: Int = 0,
    ): ByteArray {
        val elfBase = SELF_HEADER_SIZE + SELF_SEGMENT_SIZE
        val elf = makeElf(programFileSize = programFileSize)
        val result = ByteArray(elfBase + elf.size)

        // SELF header accepted by Loader::Elf64::IsSelf().
        result[0] = 0x4f
        result[1] = 0x15
        result[2] = 0x3d
        result[3] = 0x1d
        byteArrayOf(0x00, 0x01, 0x01, 0x12, 0x01, 0x01, 0x00, 0x00)
            .copyInto(result, 4)
        put64(result, 16, result.size.toLong())
        put16(result, 24, 1)
        put16(result, 26, 0x22)

        val segmentType = 0x800L or (programHeaderIndex.toLong() shl 20)
        put64(result, 32, segmentType)
        put64(result, 40, (elfBase + elf.size - 4).toLong())
        put64(result, 48, compressedSize)
        put64(result, 56, 4)

        elf.copyInto(result, elfBase)
        return result
    }

    private fun makeElf(programFileSize: Long = 4): ByteArray {
        val bytes = ByteArray(ELF_HEADER_SIZE + ELF_PROGRAM_HEADER_SIZE + 4)
        bytes[0] = 0x7f
        bytes[1] = 'E'.code.toByte()
        bytes[2] = 'L'.code.toByte()
        bytes[3] = 'F'.code.toByte()
        bytes[4] = 2 // ELFCLASS64
        bytes[5] = 1 // ELFDATA2LSB
        bytes[6] = 1 // EV_CURRENT
        bytes[7] = 9 // ELFOSABI_FREEBSD
        bytes[8] = 0 // Supported ABI version
        put16(bytes, 16, 0xfe10) // ET_DYNEXEC
        put16(bytes, 18, 62) // EM_X86_64
        put32(bytes, 20, 1)
        put64(bytes, 32, ELF_HEADER_SIZE.toLong())
        put16(bytes, 52, ELF_HEADER_SIZE)
        put16(bytes, 54, ELF_PROGRAM_HEADER_SIZE)
        put16(bytes, 56, 1)
        put16(bytes, 58, 0)

        val programHeader = ELF_HEADER_SIZE
        put64(bytes, programHeader + 8, (bytes.size - 4).toLong())
        put64(bytes, programHeader + 32, programFileSize)
        return bytes
    }

    private fun put16(bytes: ByteArray, offset: Int, value: Int) {
        bytes[offset] = value.toByte()
        bytes[offset + 1] = (value ushr 8).toByte()
    }

    private fun put32(bytes: ByteArray, offset: Int, value: Long) {
        repeat(4) { index -> bytes[offset + index] = (value ushr (8 * index)).toByte() }
    }

    private fun put64(bytes: ByteArray, offset: Int, value: Long) {
        repeat(8) { index -> bytes[offset + index] = (value ushr (8 * index)).toByte() }
    }

    private companion object {
        const val SELF_HEADER_SIZE = 32
        const val SELF_SEGMENT_SIZE = 32
        const val ELF_HEADER_SIZE = 64
        const val ELF_PROGRAM_HEADER_SIZE = 56
    }
}
