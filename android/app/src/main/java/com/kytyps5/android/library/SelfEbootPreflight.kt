package com.kytyps5.android.library

/**
 * Fail-closed preflight for the executable formats currently accepted by Kyty's ELF loader.
 *
 * This deliberately does not decrypt SELF or decompress SELF segments. Kyty's current
 * Loader::Elf64::LoadSegment only reads SELF segments when compressed_size == decompressed_size
 * and the decompressed size matches the referenced ELF program header's p_filesz.
 */
internal object SelfEbootPreflight {
    const val MAX_PREFIX_BYTES = 512 * 1024

    private const val ELF_HEADER_SIZE = 64
    private const val ELF_PROGRAM_HEADER_SIZE = 56
    private const val SELF_HEADER_SIZE = 32
    private const val SELF_SEGMENT_SIZE = 32
    private const val MAX_TABLE_ENTRIES = 4096

    private data class ElfLayout(
        val programHeaderFileSizes: List<Long>,
    )

    fun isSupportedEboot(prefix: ByteArray, fileSize: Long): Boolean {
        if (fileSize < 4L || prefix.size < 4) return false
        return when {
            hasMagic(prefix, 0, ELF_MAGIC) -> readElfLayout(prefix, 0, fileSize) != null
            hasMagic(prefix, 0, SELF_MAGIC) || hasMagic(prefix, 0, KERNEL_SELF_MAGIC) ->
                isSupportedUncompressedSelf(prefix, fileSize)
            else -> false
        }
    }

    private fun isSupportedUncompressedSelf(prefix: ByteArray, fileSize: Long): Boolean {
        if (!rangeFits(0, SELF_HEADER_SIZE.toLong(), fileSize) ||
            prefix.size < SELF_HEADER_SIZE || !hasKnownSelfIdentity(prefix)
        ) return false

        val segmentCount = u16(prefix, 24) ?: return false
        if (segmentCount !in 1..MAX_TABLE_ENTRIES) return false

        val tableBytes = segmentCount.toLong() * SELF_SEGMENT_SIZE
        if (!rangeFits(SELF_HEADER_SIZE.toLong(), tableBytes, fileSize)) return false
        val elfBase = SELF_HEADER_SIZE.toLong() + tableBytes
        val elf = readElfLayout(prefix, elfBase, fileSize) ?: return false

        var loadableSegments = 0
        repeat(segmentCount) { index ->
            val segmentOffset = SELF_HEADER_SIZE + index * SELF_SEGMENT_SIZE
            val type = u64(prefix, segmentOffset) ?: return false
            if ((type and SELF_LOADABLE_SEGMENT_FLAG) == 0L) return@repeat

            val elfProgramHeaderIndex = ((type ushr 20) and 0xfffL).toInt()
            val storedOffset = u64(prefix, segmentOffset + 8) ?: return false
            val compressedSize = u64(prefix, segmentOffset + 16) ?: return false
            val decompressedSize = u64(prefix, segmentOffset + 24) ?: return false
            if (elfProgramHeaderIndex !in elf.programHeaderFileSizes.indices ||
                compressedSize == 0L ||
                compressedSize != decompressedSize ||
                !rangeFits(storedOffset, compressedSize, fileSize) ||
                elf.programHeaderFileSizes[elfProgramHeaderIndex] != decompressedSize
            ) return false
            loadableSegments++
        }
        return loadableSegments > 0
    }

    private fun hasKnownSelfIdentity(bytes: ByteArray): Boolean {
        val first = byteArrayOf(0x00, 0x01, 0x01, 0x12, 0x01, 0x01, 0x00, 0x00)
        val second = byteArrayOf(0x10, 0x01, 0x01, 0x12, 0x01, 0x01, 0x00, 0x10)
        val tailMatches = bytes.size >= SELF_HEADER_SIZE &&
            (matches(bytes, 4, first) || matches(bytes, 4, second))
        val version = u16(bytes, 26) ?: return false
        return tailMatches && (version == 0x22 || version == 0x32)
    }

    private fun readElfLayout(
        bytes: ByteArray,
        base: Long,
        fileSize: Long,
    ): ElfLayout? {
        if (!rangeFits(base, ELF_HEADER_SIZE.toLong(), fileSize) ||
            !prefixRangeFits(bytes, base, ELF_HEADER_SIZE.toLong()) ||
            !hasMagic(bytes, base.toInt(), ELF_MAGIC)
        ) return null

        val baseIndex = base.toInt()
        if ((bytes[baseIndex + 4].toInt() and 0xff) != 2 ||
            (bytes[baseIndex + 5].toInt() and 0xff) != 1 ||
            (bytes[baseIndex + 6].toInt() and 0xff) != 1 ||
            (bytes[baseIndex + 7].toInt() and 0xff) != 9
        ) return null

        val abiVersion = bytes[baseIndex + 8].toInt() and 0xff
        if (abiVersion != 0 && abiVersion != 2) return null

        val type = u16(bytes, baseIndex + 16) ?: return null
        val machine = u16(bytes, baseIndex + 18) ?: return null
        val version = u32(bytes, baseIndex + 20) ?: return null
        val programHeaderOffset = u64(bytes, baseIndex + 32) ?: return null
        val headerSize = u16(bytes, baseIndex + 52) ?: return null
        val programHeaderEntrySize = u16(bytes, baseIndex + 54) ?: return null
        val programHeaderCount = u16(bytes, baseIndex + 56) ?: return null
        val sectionHeaderEntrySize = u16(bytes, baseIndex + 58) ?: return null

        if ((type != ET_DYNEXEC && type != ET_DYNAMIC) ||
            machine != EM_X86_64 ||
            version != 1L ||
            headerSize != ELF_HEADER_SIZE ||
            programHeaderEntrySize != ELF_PROGRAM_HEADER_SIZE ||
            programHeaderCount !in 1..MAX_TABLE_ENTRIES ||
            (sectionHeaderEntrySize != 0 && sectionHeaderEntrySize != ELF_SECTION_HEADER_SIZE)
        ) return null

        val tableBytes = programHeaderCount.toLong() * ELF_PROGRAM_HEADER_SIZE
        if (!rangeFits(programHeaderOffset, tableBytes, fileSize)) return null
        val tableStart = base + programHeaderOffset
        if (!prefixRangeFits(bytes, tableStart, tableBytes)) return null

        val fileSizes = ArrayList<Long>(programHeaderCount)
        repeat(programHeaderCount) { index ->
            val entryOffset = tableStart.toInt() + index * ELF_PROGRAM_HEADER_SIZE
            val fileBytes = u64(bytes, entryOffset + 32) ?: return null
            if (fileBytes > fileSize) return null
            fileSizes += fileBytes
        }
        return ElfLayout(fileSizes)
    }

    private fun prefixRangeFits(bytes: ByteArray, offset: Long, length: Long): Boolean =
        offset >= 0L && length >= 0L &&
            offset <= bytes.size.toLong() &&
            length <= bytes.size.toLong() - offset

    private fun rangeFits(offset: Long, length: Long, limit: Long): Boolean =
        offset >= 0L && length >= 0L && limit >= 0L &&
            offset <= limit && length <= limit - offset

    private fun hasMagic(bytes: ByteArray, offset: Int, magic: ByteArray): Boolean =
        offset >= 0 && offset <= bytes.size - magic.size &&
            matches(bytes, offset, magic)

    private fun matches(bytes: ByteArray, offset: Int, expected: ByteArray): Boolean {
        if (offset < 0 || offset > bytes.size - expected.size) return false
        return expected.indices.all { bytes[offset + it] == expected[it] }
    }

    private fun u16(bytes: ByteArray, offset: Int): Int? {
        if (offset < 0 || offset > bytes.size - 2) return null
        return (bytes[offset].toInt() and 0xff) or
            ((bytes[offset + 1].toInt() and 0xff) shl 8)
    }

    private fun u32(bytes: ByteArray, offset: Int): Long? {
        if (offset < 0 || offset > bytes.size - 4) return null
        var value = 0L
        repeat(4) { index ->
            value = value or ((bytes[offset + index].toLong() and 0xffL) shl (index * 8))
        }
        return value
    }

    private fun u64(bytes: ByteArray, offset: Int): Long? {
        if (offset < 0 || offset > bytes.size - 8) return null
        var value = 0L
        repeat(8) { index ->
            value = value or ((bytes[offset + index].toLong() and 0xffL) shl (index * 8))
        }
        return value.takeIf { it >= 0L }
    }

    private val ELF_MAGIC = byteArrayOf(0x7f, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte())
    private val SELF_MAGIC = byteArrayOf(0x4f, 0x15, 0x3d, 0x1d)
    private val KERNEL_SELF_MAGIC = byteArrayOf(0x54, 0x14, 0xf5.toByte(), 0xee.toByte())

    private const val SELF_LOADABLE_SEGMENT_FLAG = 0x800L
    private const val ET_DYNEXEC = 0xfe10
    private const val ET_DYNAMIC = 0xfe18
    private const val EM_X86_64 = 62
    private const val ELF_SECTION_HEADER_SIZE = 64
}
