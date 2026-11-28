#include "abrj/naps_outer_package.hpp"

#include "abrj/package_filesystem.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

namespace abrj {
namespace {

constexpr std::uint64_t kPfsBlockSize = 0x10000;
constexpr std::uint64_t kOuterInodeSize = 0x2c8;
constexpr std::uint64_t kMaximumOuterInodes = 4096;
constexpr std::uint64_t kMaximumDirectoryBytes = 1024 * 1024;
constexpr std::uint64_t kMaximumLayoutBytes = 64 * 1024 * 1024;
constexpr std::uint32_t kDirentFile = 2;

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

std::uint64_t read_block_start(const std::uint8_t* inode) {
    return u32_le(inode + 0x84);
}

std::uint64_t checked_block_offset(const std::uint64_t block) {
    if (block > (std::numeric_limits<std::uint64_t>::max)() /
                    kPfsBlockSize) {
        throw PackageFilesystemError("NAPS outer inode block offset overflows.");
    }
    return block * kPfsBlockSize;
}

bool safe_outer_name(const std::string_view name) {
    if (name.empty() || name == "." || name == "..") return false;
    for (const auto character : name) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte == '/' || byte == '\\' || byte == ':' ||
            byte == 0 || byte < 0x20 || byte == 0x7f) {
            return false;
        }
    }
    return true;
}

[[noreturn]] void naps_error(const std::string& message) {
    throw PackageFilesystemError("Invalid or unsupported NAPS outer package: " +
                                  message);
}

bool read_exact(
    const IReadOnlyByteSource& source,
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) {
    std::uint64_t completed = 0;
    while (completed < destination.size()) {
        const auto amount = source.read_at(
            offset + completed,
            destination.subspan(static_cast<std::size_t>(completed)));
        if (amount == 0) return false;
        const auto remaining =
            destination.size() - static_cast<std::size_t>(completed);
        if (amount > remaining) {
            throw ByteSourceError("NAPS source returned more bytes than requested.");
        }
        completed += amount;
    }
    return true;
}

struct OuterFile {
    bool found{false};
    std::uint64_t start_block{0};
    std::uint64_t size{0};
};

} // namespace

NapsOuterPackageView open_naps_outer_package(
    std::shared_ptr<const IReadOnlyByteSource> package) {
    auto container = open_fih_package(std::move(package));
    if (container.metadata.finalized_retail) {
        naps_error("retail/submitted FIH packages require a separately authorized decrypt provider.");
    }
    if (!container.metadata.pfs_header_valid) {
        naps_error("debug outer PFS superblock is not structurally validated.");
    }
    if (container.metadata.pfs_encrypted ||
        (container.metadata.pfs_mode & 0x0004) != 0) {
        naps_error("encrypted outer PFS is not opened without an authorized decryption provider.");
    }
    if ((container.metadata.pfs_mode & 0x0003) != 0x0001) {
        naps_error("outer inode mode is not the special signed 32-bit NAPS layout.");
    }

    if (container.metadata.superblock_offset <
        container.metadata.pfs_offset) {
        naps_error("superblock offset precedes the PFS segment.");
    }
    const auto superblock_relative =
        container.metadata.superblock_offset - container.metadata.pfs_offset;
    const auto table_relative = superblock_relative + kPfsBlockSize;
    if (table_relative < superblock_relative ||
        table_relative > container.outer_pfs->size()) {
        naps_error("outer inode table starts outside the PFS segment.");
    }

    std::array<std::uint8_t, 0x380> superblock{};
    if (!read_exact(*container.outer_pfs, superblock_relative, superblock)) {
        naps_error("outer PFS superblock is truncated.");
    }
    const auto outer_block_count = u64_le(superblock.data() + 0x28);
    const auto inode_count = u64_le(superblock.data() + 0x30);
    const auto volume_bytes = checked_block_offset(outer_block_count);
    if (outer_block_count == 0 ||
        volume_bytes > container.outer_pfs->size()) {
        naps_error("outer PFS block count exceeds its declared segment.");
    }
    if (inode_count == 0 || inode_count > kMaximumOuterInodes) {
        naps_error("outer inode count is zero or exceeds 4096.");
    }

    const auto table_size = inode_count * kOuterInodeSize;
    if (table_relative > volume_bytes ||
        table_size > volume_bytes - table_relative ||
        table_size > static_cast<std::uint64_t>(
            (std::numeric_limits<std::size_t>::max)())) {
        naps_error("outer inode table exceeds the declared PFS volume.");
    }
    std::vector<std::uint8_t> table(static_cast<std::size_t>(table_size));
    if (!read_exact(*container.outer_pfs, table_relative, table)) {
        naps_error("outer inode table is truncated.");
    }

    OuterFile pfs_image;
    OuterFile naps_layout;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> directory_ranges;

    for (std::uint64_t index = 0; index < inode_count; ++index) {
        const auto inode_offset = static_cast<std::size_t>(
            index * kOuterInodeSize);
        const auto* inode = table.data() + inode_offset;
        const auto mode = u16_le(inode);
        if ((mode & 0xf000) != 0x4000) continue;

        const auto directory_size = u64_le(inode + 0x08);
        const auto directory_block = read_block_start(inode);
        if (directory_size > kMaximumDirectoryBytes) {
            naps_error("outer directory inode size exceeds 1 MiB.");
        }
        if (directory_size == 0) continue;
        const auto directory_offset = checked_block_offset(directory_block);
        if (directory_offset < table_relative + table_size) {
            naps_error("outer directory data overlaps the superblock or inode table.");
        }
        if (directory_block >= outer_block_count ||
            directory_offset > volume_bytes ||
            directory_size > volume_bytes - directory_offset) {
            naps_error("outer directory data range exceeds the declared PFS volume.");
        }
        if (directory_size > static_cast<std::uint64_t>(
            (std::numeric_limits<std::size_t>::max)())) {
            naps_error("outer directory size exceeds host address space.");
        }
        std::vector<std::uint8_t> directory(
            static_cast<std::size_t>(directory_size));
        if (!read_exact(*container.outer_pfs, directory_offset, directory)) {
            naps_error("outer directory data is truncated.");
        }
        directory_ranges.emplace_back(directory_offset, directory_size);

        for (std::size_t position = 0;
             position + 16 <= directory.size();) {
            const auto child_inode = u32_le(directory.data() + position);
            const auto type = u32_le(directory.data() + position + 4);
            const auto name_size = u32_le(directory.data() + position + 8);
            const auto record_size = u32_le(directory.data() + position + 12);
            if (record_size == 0) break;
            if (record_size < 16 ||
                record_size > directory.size() - position ||
                name_size == 0 ||
                name_size > record_size - 16 ||
                child_inode >= inode_count) {
                naps_error("outer directory record has invalid size, name or inode reference.");
            }

            const auto* name_data = directory.data() + position + 16;
            const auto terminator = std::find(
                name_data, name_data + name_size, std::uint8_t{0});
            if (terminator != name_data + name_size - 1) {
                naps_error("outer directory filename is not a single trailing-NUL component.");
            }
            const std::string name(
                reinterpret_cast<const char*>(name_data),
                static_cast<std::size_t>(terminator - name_data));
            if (!safe_outer_name(name)) {
                naps_error("outer directory contains an unsafe filename.");
            }

            if (type == kDirentFile &&
                (name == "pfs_image.dat" ||
                 name == "naps_pkg_layout.dat")) {
                const auto child_offset = static_cast<std::size_t>(
                    child_inode * kOuterInodeSize);
                const auto* child = table.data() + child_offset;
                const auto child_mode = u16_le(child);
                if ((child_mode & 0xf000) != 0x8000) {
                    naps_error("outer file entry points to a non-file inode.");
                }
                OuterFile* target = name == "pfs_image.dat"
                    ? &pfs_image : &naps_layout;
                if (target->found) {
                    naps_error("duplicate " + name + " entries were found.");
                }
                target->found = true;
                target->start_block = read_block_start(child);
                target->size = u64_le(child + 0x08);
            }

            position += record_size;
        }
    }

    if (!pfs_image.found || !naps_layout.found) {
        naps_error("required pfs_image.dat or naps_pkg_layout.dat entry is missing.");
    }
    if (pfs_image.start_block != 0) {
        naps_error("pfs_image.dat does not start at outer PFS block zero.");
    }
    if (pfs_image.size == 0 || pfs_image.size > volume_bytes) {
        naps_error("nested PFS image size exceeds the declared outer volume.");
    }
    const auto superblock_relative =
        container.metadata.superblock_offset - container.metadata.pfs_offset;
    if (pfs_image.size > superblock_relative) {
        naps_error("data-first pfs_image.dat overlaps the outer PFS superblock and inode metadata.");
    }
    const auto outer_metadata_end = table_relative + table_size;
    for (std::size_t index = 0; index < directory_ranges.size(); ++index) {
        const auto [directory_offset, directory_size] = directory_ranges[index];
        if (directory_offset < pfs_image.size ||
            directory_offset < outer_metadata_end) {
            naps_error("outer directory data overlaps pfs_image.dat or outer metadata.");
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            const auto [previous_offset, previous_size] = directory_ranges[previous];
            if (directory_offset < previous_offset + previous_size &&
                previous_offset < directory_offset + directory_size) {
                naps_error("outer directory data ranges overlap.");
            }
        }
    }
    if (naps_layout.size < 16 ||
        naps_layout.size > kMaximumLayoutBytes) {
        naps_error("NAPS layout file size is invalid or exceeds 64 MiB.");
    }

    const auto layout_offset = checked_block_offset(naps_layout.start_block);
    if (naps_layout.start_block >= outer_block_count ||
        layout_offset > volume_bytes ||
        naps_layout.size > volume_bytes - layout_offset) {
        naps_error("NAPS layout file range exceeds the declared outer volume.");
    }
    if (layout_offset < pfs_image.size ||
        layout_offset < outer_metadata_end) {
        naps_error("NAPS layout file overlaps the data-first image or outer metadata.");
    }
    for (const auto [directory_offset, directory_size] : directory_ranges) {
        if (layout_offset < directory_offset + directory_size &&
            directory_offset < layout_offset + naps_layout.size) {
            naps_error("NAPS layout metadata overlaps an outer directory range.");
        }
    }

    auto inner_image = std::make_shared<ByteSourceSlice>(
        container.outer_pfs, 0, pfs_image.size);
    auto layout = std::make_shared<ByteSourceSlice>(
        container.outer_pfs, layout_offset, naps_layout.size);

    return {
        std::move(container),
        std::move(inner_image),
        std::move(layout),
        pfs_image.size
    };
}

} // namespace abrj
