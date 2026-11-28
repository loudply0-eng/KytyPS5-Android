#include "abrj/fih_package.hpp"
#include "abrj/package_filesystem.hpp"

#include <array>
#include <limits>
#include <span>
#include <string>
#include <utility>

namespace abrj {
namespace {

constexpr std::uint64_t kFihHeaderRegion = 0x10000;
constexpr std::uint64_t kPfsBlockSize = 0x10000;
constexpr std::uint64_t kPfsProbeSize = 0x24;
constexpr std::uint64_t kCntHeaderSize = 0x5a0;
constexpr std::uint64_t kPfsVersion = 2;
constexpr std::uint64_t kPfsMagic = 20130315;
constexpr std::uint16_t kPfsEncryptedFlag = 0x0004;

bool read_exact(
    const IReadOnlyByteSource& source,
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) {
    std::uint64_t completed = 0;
    while (completed < destination.size()) {
        const auto remaining = destination.size() - static_cast<std::size_t>(completed);
        const auto obtained = source.read_at(
            offset + completed,
            destination.subspan(static_cast<std::size_t>(completed)));
        if (obtained == 0) return false;
        if (obtained > remaining) {
            throw ByteSourceError("FIH source returned more bytes than requested.");
        }
        completed += obtained;
    }
    return true;
}

std::uint16_t u16_le(const std::uint8_t* bytes) {
    return static_cast<std::uint16_t>(bytes[0]) |
           (static_cast<std::uint16_t>(bytes[1]) << 8);
}

std::uint32_t u32_le(const std::uint8_t* bytes) {
    return static_cast<std::uint32_t>(bytes[0]) |
           (static_cast<std::uint32_t>(bytes[1]) << 8) |
           (static_cast<std::uint32_t>(bytes[2]) << 16) |
           (static_cast<std::uint32_t>(bytes[3]) << 24);
}

std::uint64_t u64_le(const std::uint8_t* bytes) {
    std::uint64_t result = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        result |= static_cast<std::uint64_t>(bytes[index]) << (index * 8);
    }
    return result;
}

[[noreturn]] void invalid(const std::string& detail) {
    throw PackageFilesystemError("Invalid PS5 FIH package: " + detail);
}

} // namespace

FihPackageView open_fih_package(
    std::shared_ptr<const IReadOnlyByteSource> package) {
    if (!package) {
        throw std::invalid_argument("FIH package view requires an opened byte source.");
    }

    if (package->size() < kFihHeaderRegion) {
        invalid("the 64 KiB header region is truncated.");
    }

    std::array<std::uint8_t, 0xa8> header{};
    if (!read_exact(*package, 0, header)) {
        invalid("fixed header fields could not be read.");
    }
    if (header[0] != 0x7f || header[1] != 'F' ||
        header[2] != 'I' || header[3] != 'H') {
        invalid("FIH signature is missing.");
    }

    FihPackageMetadata metadata;
    const auto marker = header[0x05];
    metadata.format_version = u16_le(header.data() + 0x06);
    metadata.pfs_offset = u64_le(header.data() + 0x10);
    metadata.pfs_size = u64_le(header.data() + 0x18);
    metadata.superblock_offset = u64_le(header.data() + 0x20);
    metadata.cnt_offset = u64_le(header.data() + 0x58);
    metadata.cnt_size = u64_le(header.data() + 0xa0);
    metadata.finalized_retail = marker == 0x80;

    if (marker != 0x00 && marker != 0x80) {
        invalid("the signed-byte marker is unknown.");
    }
    if (metadata.format_version != 3 ||
        metadata.pfs_offset != kFihHeaderRegion ||
        metadata.pfs_size == 0 ||
        metadata.pfs_size % kPfsBlockSize != 0) {
        invalid("format version or PFS segment geometry is invalid.");
    }

    const auto package_size = package->size();
    if (metadata.pfs_offset > package_size ||
        metadata.pfs_size > package_size - metadata.pfs_offset) {
        invalid("the outer PFS segment extends beyond the source file.");
    }
    const auto pfs_end = metadata.pfs_offset + metadata.pfs_size;
    if (metadata.cnt_offset != pfs_end) {
        invalid("the embedded CNT segment does not immediately follow the outer PFS segment.");
    }
    if (metadata.cnt_size != 0 &&
        (metadata.cnt_offset > package_size ||
         metadata.cnt_size > package_size - metadata.cnt_offset)) {
        invalid("the embedded CNT segment extends beyond the source file.");
    }

    if (metadata.superblock_offset < metadata.pfs_offset ||
        metadata.superblock_offset - metadata.pfs_offset > metadata.pfs_size ||
        kPfsProbeSize > metadata.pfs_size -
            (metadata.superblock_offset - metadata.pfs_offset) ||
        (metadata.superblock_offset - metadata.pfs_offset) % kPfsBlockSize != 0) {
        invalid("the outer PFS superblock offset is outside the PFS segment or is unaligned.");
    }

    if (!metadata.finalized_retail) {
        std::array<std::uint8_t, kPfsProbeSize> superblock{};
        if (!read_exact(*package, metadata.superblock_offset, superblock)) {
            invalid("the debug outer PFS superblock is truncated.");
        }

        metadata.pfs_version = u64_le(superblock.data());
        metadata.pfs_magic = u64_le(superblock.data() + 0x08);
        const auto pfs_flags = u16_le(superblock.data() + 0x1c);
        metadata.pfs_mode = pfs_flags;
        metadata.pfs_block_size = u32_le(superblock.data() + 0x20);
        metadata.pfs_encrypted = (pfs_flags & kPfsEncryptedFlag) != 0;

        if (metadata.pfs_version != kPfsVersion ||
            metadata.pfs_magic != kPfsMagic ||
            metadata.pfs_block_size != kPfsBlockSize) {
            invalid("the debug outer PFS superblock is invalid or unsupported.");
        }
        metadata.pfs_header_valid = true;
    }

    std::shared_ptr<const IReadOnlyByteSource> cnt_view;
    if (metadata.cnt_size != 0) {
        if (metadata.cnt_size < kCntHeaderSize) {
            invalid("the embedded CNT metadata segment is shorter than its fixed header.");
        }
        std::array<std::uint8_t, 4> cnt_magic{};
        if (!read_exact(*package, metadata.cnt_offset, cnt_magic) ||
            cnt_magic != std::array<std::uint8_t, 4>{0x7f, 'C', 'N', 'T'}) {
            invalid("the embedded CNT metadata signature is missing.");
        }
        cnt_view = std::make_shared<ByteSourceSlice>(
            package, metadata.cnt_offset, metadata.cnt_size);
    } else if (!metadata.finalized_retail) {
        invalid("a debug FIH package must contain an embedded CNT metadata segment.");
    }

    auto pfs_view = std::make_shared<ByteSourceSlice>(
        package, metadata.pfs_offset, metadata.pfs_size);

    return {
        std::move(metadata),
        std::move(package),
        std::move(pfs_view),
        std::move(cnt_view)
    };
}

} // namespace abrj
