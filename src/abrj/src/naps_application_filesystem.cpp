#include "abrj/naps_application_filesystem.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <optional>
namespace abrj {
namespace {

constexpr std::uint64_t kNapsPfsBlockSize = 0x10000;
constexpr std::uint64_t kNapsInodeSize = 0xa8;
constexpr std::uint64_t kMaximumInodes = 1'000'000;
constexpr std::uint64_t kMaximumInodeTableBytes = 256 * 1024 * 1024;
constexpr std::uint64_t kMaximumDirectoryBytes = 16 * 1024 * 1024;
constexpr std::uint64_t kMaximumTotalDirectoryBytes = 256 * 1024 * 1024;
constexpr std::size_t kMaximumApplicationEntries = 250'000;
constexpr std::size_t kMaximumDirectoryRecords = 250'000;
constexpr std::size_t kMaximumFilenameBytes = 255;
constexpr std::size_t kMaximumPathBytes = 4096;
constexpr std::size_t kMaximumDirectoryDepth = 64;

constexpr std::uint32_t kDirentFile = 2;
constexpr std::uint32_t kDirentDirectory = 3;
constexpr std::uint32_t kDirentDot = 4;
constexpr std::uint32_t kDirentDotDot = 5;
constexpr std::uint16_t kDirectoryMode = 0x4000;
constexpr std::uint16_t kFileMode = 0x8000;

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

std::uint64_t checked_add(
    const std::uint64_t left,
    const std::uint64_t right,
    const char* what) {
    if (right > (std::numeric_limits<std::uint64_t>::max)() - left) {
        throw PackageFilesystemError(
            std::string("NAPS application ") + what + " overflows.");
    }
    return left + right;
}

std::uint64_t align_up(
    const std::uint64_t value,
    const std::uint64_t alignment) {
    const auto remainder = value % alignment;
    return remainder == 0
        ? value
        : checked_add(value, alignment - remainder, "alignment");
}

bool range_fits(
    const std::uint64_t offset,
    const std::uint64_t length,
    const std::uint64_t total) {
    return offset <= total && length <= total - offset;
}

std::string parent_path(std::string_view path) {
    const auto separator = path.find_last_of('/');
    if (separator == std::string_view::npos) return {};
    return std::string(path.substr(0, separator));
}

[[noreturn]] void app_error(const std::string& message) {
    throw PackageFilesystemError(
        "Invalid or unsupported NAPS application tree: " + message);
}

} // namespace

NapsApplicationFilesystem::NapsApplicationFilesystem(
    std::shared_ptr<NapsLayoutReader> logical_image)
    : logical_image_(std::move(logical_image)) {}

std::shared_ptr<NapsApplicationFilesystem> NapsApplicationFilesystem::mount(
    std::shared_ptr<NapsLayoutReader> logical_image) {
    if (!logical_image) {
        throw std::invalid_argument(
            "NAPS application filesystem requires a logical image reader.");
    }
    auto filesystem = std::shared_ptr<NapsApplicationFilesystem>(
        new NapsApplicationFilesystem(std::move(logical_image)));
    filesystem->initialize();
    return filesystem;
}

std::vector<std::uint8_t> NapsApplicationFilesystem::read_logical(
    const std::uint64_t offset,
    const std::size_t length) const {
    if (!range_fits(offset, length, logical_image_->logical_size())) {
        app_error("metadata range exceeds the logical image.");
    }
    std::vector<std::uint8_t> bytes(length);
    if (logical_image_->read_logical_at(offset, bytes) != length) {
        app_error("logical image returned a short metadata read.");
    }
    return bytes;
}

void NapsApplicationFilesystem::initialize() {
    metadata_base_ = logical_image_->probe_inner_pfs_superblock();
    if (!range_fits(metadata_base_, 0x100, logical_image_->logical_size())) {
        app_error("inner PFS superblock range is invalid.");
    }
    const auto superblock = read_logical(metadata_base_, 0x100);
    const auto version = u64_le(superblock.data());
    const auto magic = u64_le(superblock.data() + 0x08);
    const auto block_size = u32_le(superblock.data() + 0x20);
    const auto inode_count = u64_le(superblock.data() + 0x30);

    if (version != 2 || magic != 20130315) {
        app_error("inner PFS superblock signature is invalid.");
    }
    if (block_size != kNapsPfsBlockSize) {
        app_error("inner PFS block size is not 64 KiB.");
    }
    if (inode_count == 0 || inode_count > kMaximumInodes) {
        app_error("inner inode count is zero or exceeds the one-million safety limit.");
    }

    const auto inodes_per_block = block_size / kNapsInodeSize;
    const auto table_blocks =
        inode_count / inodes_per_block +
        (inode_count % inodes_per_block != 0 ? 1 : 0);
    const auto table_size = table_blocks * block_size;
    if (table_size > kMaximumInodeTableBytes) {
        app_error("inner inode table exceeds the 256 MiB metadata limit.");
    }
    const auto table_offset =
        checked_add(metadata_base_, block_size, "inode table offset");
    if (!range_fits(table_offset, table_size, logical_image_->logical_size()) ||
        table_size > static_cast<std::uint64_t>(
            (std::numeric_limits<std::size_t>::max)())) {
        app_error("inner inode table exceeds the logical image.");
    }
    nodes_.resize(static_cast<std::size_t>(inode_count));
    {
        // Release the potentially large padded inode table before walking the
        // directory tree, so index construction does not retain two copies of
        // large metadata structures at once.
        const auto table = read_logical(
            table_offset, static_cast<std::size_t>(table_size));
        for (std::uint64_t index = 0; index < inode_count; ++index) {
            const auto block_index = index / inodes_per_block;
            const auto within_block = index % inodes_per_block;
            const auto position = static_cast<std::size_t>(
                block_index * block_size + within_block * kNapsInodeSize);
            const auto* inode = table.data() + position;

            Node node;
            node.mode = u16_le(inode);
            node.size = u64_le(inode + 0x08);
            node.logical_offset = u64_le(inode + 0x60);
            node.directory = (node.mode & 0xf000) == kDirectoryMode;
            node.regular_file = (node.mode & 0xf000) == kFileMode;
            nodes_[static_cast<std::size_t>(index)] = node;
        }
    }

    entries_.clear();
    id_to_path_.clear();
    indexed_directory_bytes_ = 0;
    indexed_directory_records_ = 0;
    next_entry_id_ = 1;

    Entry root;
    root.info = {0, "", PackageEntryKind::Directory, 0};
    root.logical_offset = 0;
    entries_.emplace("", root);
    id_to_path_.emplace(0, "");

    std::vector<bool> visited(nodes_.size(), false);
    enumerate_directory(0, "", false, 0, visited);

    std::vector<PackageEntryInfo> index;
    index.reserve(entries_.size() > 0 ? entries_.size() - 1 : 0);
    for (const auto& item : entries_) {
        if (!item.first.empty()) index.push_back(item.second.info);
    }
    const auto validation = validate_package_index(index);
    if (!validation.valid) {
        app_error("application index validation failed: " + validation.detail);
    }
    const auto eboot = entries_.find("eboot.bin");
    if (eboot == entries_.end() ||
        eboot->second.info.kind != PackageEntryKind::File) {
        app_error("the uroot application tree does not contain a root eboot.bin.");
    }
}

void NapsApplicationFilesystem::enumerate_directory(
    const std::uint32_t inode,
    const std::string& prefix,
    const bool inside_uroot,
    const std::size_t depth,
    std::vector<bool>& visited) {
    if (depth > kMaximumDirectoryDepth) {
        app_error("directory tree exceeds the maximum depth.");
    }
    if (inode >= nodes_.size()) {
        app_error("directory entry references an inode outside the table.");
    }
    if (visited[inode]) {
        app_error("directory inode cycle or repeated directory reference detected.");
    }
    visited[inode] = true;

    const auto& directory_node = nodes_[inode];
    if (!directory_node.directory) {
        app_error("directory entry points to a non-directory inode.");
    }
    if (directory_node.size > kMaximumDirectoryBytes ||
        !range_fits(directory_node.logical_offset,
                    directory_node.size,
                    logical_image_->logical_size())) {
        app_error("directory inode size or logical range is invalid.");
    }
    if (directory_node.size >
        kMaximumTotalDirectoryBytes - indexed_directory_bytes_) {
        app_error("directory metadata exceeds the 256 MiB aggregate limit.");
    }
    indexed_directory_bytes_ += directory_node.size;

    struct ChildDirectory {
        std::uint32_t inode;
        std::string path;
        bool inside_uroot;
    };
    std::vector<ChildDirectory> child_directories;

    {
        // Parse records into a bounded work list, then release the directory
        // byte buffer before recursively visiting child directories.
        const auto directory = read_logical(
            directory_node.logical_offset,
            static_cast<std::size_t>(directory_node.size));

        std::size_t position = 0;
        while (position + 16 <= directory.size()) {
            const auto child_inode = u32_le(directory.data() + position);
            const auto type = u32_le(directory.data() + position + 4);
            const auto name_size = u32_le(directory.data() + position + 8);
            const auto record_size = u32_le(directory.data() + position + 12);
            if (record_size == 0) break;

            if (record_size < 16 ||
                record_size > directory.size() - position ||
                name_size == 0 ||
                name_size > record_size - 16 ||
                child_inode >= nodes_.size()) {
                app_error("directory record size, name length or inode reference is invalid.");
            }
            if (type != kDirentFile && type != kDirentDirectory &&
                type != kDirentDot && type != kDirentDotDot) {
                app_error("directory record has an unsupported entry type.");
            }

            const auto* name_data = directory.data() + position + 16;
            if (name_data[name_size - 1] != 0 ||
                std::find(name_data, name_data + name_size - 1, 0) !=
                    name_data + name_size - 1) {
                app_error("directory name is not a single NUL-terminated component.");
            }
            const std::string name(
                reinterpret_cast<const char*>(name_data), name_size - 1);
            position += record_size;

            if (type == kDirentDot || type == kDirentDotDot) continue;
            if (!is_safe_package_relative_path(name)) {
                app_error("directory entry contains an unsafe or invalid UTF-8 filename.");
            }
            if (++indexed_directory_records_ > kMaximumDirectoryRecords) {
                app_error("aggregate directory record count exceeds the 250,000-entry safety limit.");
            }

            const bool is_uroot = !inside_uroot && name == "uroot";
            const bool child_inside_uroot = inside_uroot || is_uroot;
            const auto child_path = is_uroot
                ? std::string{}
                : prefix.empty() ? name : prefix + "/" + name;
            if (child_path.size() > kMaximumPathBytes) {
                app_error("application path exceeds the 4096-byte safety limit.");
            }

            const auto& child = nodes_[child_inode];
            const bool is_directory = type == kDirentDirectory;
            if ((is_directory && !child.directory) ||
                (!is_directory && !child.regular_file)) {
                app_error("directory record type disagrees with its inode mode.");
            }

            if (is_directory) {
                if (child_inside_uroot && !is_uroot) {
                    if (entries_.size() >= kMaximumApplicationEntries) {
                        app_error("application tree exceeds the 250,000-entry limit.");
                    }
                    Entry entry;
                    entry.info = {
                        next_entry_id_++,
                        child_path,
                        PackageEntryKind::Directory,
                        0
                    };
                    entry.logical_offset = child.logical_offset;
                    if (!entries_.emplace(child_path, entry).second) {
                        app_error("duplicate directory path in the application tree.");
                    }
                    id_to_path_.emplace(entry.info.id, child_path);
                }
                child_directories.push_back({
                    child_inode, child_path, child_inside_uroot
                });
                continue;
            }

            if (!child_inside_uroot) continue;
            if (entries_.size() >= kMaximumApplicationEntries) {
                app_error("application tree exceeds the 250,000-entry limit.");
            }
            if (!range_fits(
                    child.logical_offset,
                    child.size,
                    logical_image_->logical_size())) {
                app_error("file inode logical range exceeds the NAPS image.");
            }

            Entry entry;
            entry.info = {
                next_entry_id_++,
                child_path,
                PackageEntryKind::File,
                child.size
            };
            entry.logical_offset = child.logical_offset;
            if (!entries_.emplace(child_path, entry).second) {
                app_error("duplicate file path in the application tree.");
            }
            id_to_path_.emplace(entry.info.id, child_path);
        }
    }

    for (const auto& child : child_directories) {
        enumerate_directory(
            child.inode, child.path, child.inside_uroot,
            depth + 1, visited);
    }
}

std::optional<PackageEntryInfo> NapsApplicationFilesystem::stat(
    const std::string_view relative_path) const {
    if (!is_safe_package_relative_path(relative_path, true)) {
        throw std::invalid_argument(
            "NAPS application lookup path is not a safe relative path.");
    }
    const auto found = entries_.find(std::string(relative_path));
    if (found == entries_.end()) return std::nullopt;
    return found->second.info;
}

std::vector<PackageEntryInfo> NapsApplicationFilesystem::list(
    const std::string_view relative_directory) const {
    if (!is_safe_package_relative_path(relative_directory, true)) {
        throw std::invalid_argument(
            "NAPS application directory path is not a safe relative path.");
    }
    const auto directory = entries_.find(std::string(relative_directory));
    if (directory == entries_.end() ||
        directory->second.info.kind != PackageEntryKind::Directory) {
        throw PackageFilesystemError(
            "NAPS application path is not a directory.");
    }

    std::vector<PackageEntryInfo> result;
    for (const auto& item : entries_) {
        const auto& path = item.first;
        if (path.empty() || path == relative_directory) continue;
        if (parent_path(path) == relative_directory) {
            result.push_back(item.second.info);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.path < right.path;
    });
    return result;
}

std::size_t NapsApplicationFilesystem::read_at(
    const std::uint64_t entry_id,
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) const {
    if (destination.empty()) return 0;
    const auto path = id_to_path_.find(entry_id);
    if (path == id_to_path_.end()) {
        throw PackageFilesystemError(
            "NAPS application entry ID is unknown.");
    }
    const auto found = entries_.find(path->second);
    if (found == entries_.end() ||
        found->second.info.kind != PackageEntryKind::File) {
        throw PackageFilesystemError(
            "NAPS application entry ID is not a regular file.");
    }
    const auto& entry = found->second;
    if (offset >= entry.info.size) return 0;

    const auto available = entry.info.size - offset;
    const auto wanted = static_cast<std::size_t>(
        std::min<std::uint64_t>(available, destination.size()));
    const auto obtained = logical_image_->read_file_at(
        entry.logical_offset,
        entry.info.size,
        offset,
        destination.first(wanted));
    if (obtained != wanted) {
        app_error("logical image returned a short application-file read.");
    }
    return obtained;
}

void NapsApplicationFilesystem::require_directly_readable_files() const {
    for (const auto& [path, entry] : entries_) {
        if (entry.info.kind != PackageEntryKind::File) continue;
        if (!logical_image_->can_read_file_without_decoder(
                entry.logical_offset, entry.info.size)) {
            throw PackageFilesystemError(
                "NAPS application file requires a verified block decoder: " +
                path);
        }
    }
}

NapsApplicationMount mount_naps_application_package(
    std::shared_ptr<const IReadOnlyByteSource> package,
    std::shared_ptr<const INapsBlockDecoder> decoder) {
    auto outer = open_naps_outer_package(std::move(package));
    auto logical = NapsLayoutReader::open(
        outer.inner_image, outer.naps_layout, std::move(decoder));
    auto application_filesystem =
        NapsApplicationFilesystem::mount(logical);
    std::shared_ptr<CntPackageFilesystem> cnt_filesystem;
    if (outer.container.cnt_metadata) {
        cnt_filesystem =
            CntPackageFilesystem::mount(outer.container.cnt_metadata);
    }
    auto filesystem = OverlayPackageFileSystem::compose(
        application_filesystem, cnt_filesystem);

    return {
        std::move(outer),
        std::move(logical),
        std::move(application_filesystem),
        std::move(cnt_filesystem),
        std::move(filesystem)
    };
}

} // namespace abrj
