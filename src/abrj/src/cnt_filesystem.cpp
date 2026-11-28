#include "abrj/cnt_filesystem.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include <optional>
namespace abrj {
namespace {

constexpr std::uint64_t kCntHeaderSize = 0x5a0;
constexpr std::uint64_t kCntEntrySize = 0x20;
constexpr std::uint32_t kMaximumCntEntries = 0x10000;
constexpr std::uint32_t kEntryNamesId = 0x0200;
constexpr std::uint32_t kParamJsonId = 0x2000;
constexpr std::uint32_t kEncryptedEntryFlag = 0x80000000u;
constexpr std::uint64_t kMaximumEntryNamesSize = 16 * 1024 * 1024;
constexpr std::size_t kMaximumMergedEntries = 500'000;
constexpr std::size_t kMaximumMergedDepth = 128;

std::uint32_t read_u32_be(const std::uint8_t* bytes) {
    return (static_cast<std::uint32_t>(bytes[0]) << 24) |
           (static_cast<std::uint32_t>(bytes[1]) << 16) |
           (static_cast<std::uint32_t>(bytes[2]) << 8) |
           static_cast<std::uint32_t>(bytes[3]);
}

bool range_fits(
    const std::uint64_t offset,
    const std::uint64_t length,
    const std::uint64_t total) {
    return offset <= total && length <= total - offset;
}

void read_exact(
    const IReadOnlyByteSource& source,
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) {
    std::size_t completed = 0;
    while (completed < destination.size()) {
        const auto obtained = source.read_at(
            offset + completed,
            destination.subspan(completed));
        if (obtained == 0) {
            throw PackageFilesystemError(
                "CNT metadata ended before the requested range.");
        }
        if (obtained > destination.size() - completed) {
            throw PackageFilesystemError(
                "CNT byte source returned more data than requested.");
        }
        completed += obtained;
    }
}

std::string parent_path(std::string_view path) {
    const auto separator = path.find_last_of('/');
    if (separator == std::string_view::npos) return {};
    return std::string(path.substr(0, separator));
}

std::string cnt_application_path(std::string name) {
    if (name.empty() || name.size() > 4096 ||
        !is_safe_package_relative_path(name)) {
        throw PackageFilesystemError(
            "CNT ENTRY_NAMES contains an unsafe or overlong application path.");
    }

    std::size_t component_start = 0;
    for (std::size_t index = 0; index <= name.size(); ++index) {
        if (index != name.size() && name[index] != '/') continue;
        if (index - component_start > 255) {
            throw PackageFilesystemError(
                "CNT ENTRY_NAMES contains a path component longer than 255 bytes.");
        }
        component_start = index + 1;
    }

    // CNT auxiliary entries are system metadata. Match the established
    // NAPS extraction convention by placing every declared name below
    // sce_sys/, including names that already contain subdirectories.
    std::string path = "sce_sys/" + name;
    if (!is_safe_package_relative_path(path) || path.size() > 4096) {
        throw PackageFilesystemError(
            "CNT application path is not canonical after sce_sys prefixing.");
    }
    return path;
}
[[noreturn]] void cnt_error(const std::string& detail) {
    throw PackageFilesystemError("Invalid or unsupported CNT metadata: " + detail);
}

} // namespace

CntPackageFilesystem::CntPackageFilesystem(
    std::shared_ptr<const IReadOnlyByteSource> cnt_metadata)
    : cnt_metadata_(std::move(cnt_metadata)) {}

std::shared_ptr<CntPackageFilesystem> CntPackageFilesystem::mount(
    std::shared_ptr<const IReadOnlyByteSource> cnt_metadata) {
    if (!cnt_metadata) {
        throw std::invalid_argument(
            "CNT filesystem requires a bounded source for the CNT segment.");
    }
    auto filesystem = std::shared_ptr<CntPackageFilesystem>(
        new CntPackageFilesystem(std::move(cnt_metadata)));
    filesystem->initialize();
    return filesystem;
}

void CntPackageFilesystem::initialize() {
    if (cnt_metadata_->size() < kCntHeaderSize) {
        cnt_error("fixed header region is truncated.");
    }

    std::array<std::uint8_t, 4> magic{};
    read_exact(*cnt_metadata_, 0, magic);
    if (magic != std::array<std::uint8_t, 4>{0x7f, 'C', 'N', 'T'}) {
        cnt_error("CNT signature is missing.");
    }

    std::array<std::uint8_t, 0x30> fixed{};
    read_exact(*cnt_metadata_, 0x10, fixed);
    const auto entry_count = read_u32_be(fixed.data());
    const auto table_offset = read_u32_be(fixed.data() + 0x08);
    const auto body_offset =
        (static_cast<std::uint64_t>(fixed[0x10]) << 56) |
        (static_cast<std::uint64_t>(fixed[0x11]) << 48) |
        (static_cast<std::uint64_t>(fixed[0x12]) << 40) |
        (static_cast<std::uint64_t>(fixed[0x13]) << 32) |
        (static_cast<std::uint64_t>(fixed[0x14]) << 24) |
        (static_cast<std::uint64_t>(fixed[0x15]) << 16) |
        (static_cast<std::uint64_t>(fixed[0x16]) << 8) |
        static_cast<std::uint64_t>(fixed[0x17]);
    const auto body_size =
        (static_cast<std::uint64_t>(fixed[0x18]) << 56) |
        (static_cast<std::uint64_t>(fixed[0x19]) << 48) |
        (static_cast<std::uint64_t>(fixed[0x1a]) << 40) |
        (static_cast<std::uint64_t>(fixed[0x1b]) << 32) |
        (static_cast<std::uint64_t>(fixed[0x1c]) << 24) |
        (static_cast<std::uint64_t>(fixed[0x1d]) << 16) |
        (static_cast<std::uint64_t>(fixed[0x1e]) << 8) |
        static_cast<std::uint64_t>(fixed[0x1f]);

    if (entry_count == 0 || entry_count > kMaximumCntEntries) {
        cnt_error("entry count is zero or exceeds the 65536-record limit.");
    }
    const auto table_bytes =
        static_cast<std::uint64_t>(entry_count) * kCntEntrySize;
    if (table_offset < kCntHeaderSize ||
        !range_fits(table_offset, table_bytes, cnt_metadata_->size())) {
        cnt_error("entry table offset or size exceeds the CNT segment.");
    }
    const auto table_end =
        static_cast<std::uint64_t>(table_offset) + table_bytes;
    if (body_offset < table_end ||
        !range_fits(body_offset, body_size, cnt_metadata_->size())) {
        cnt_error("declared payload body overlaps the entry table or exceeds the CNT segment.");
    }
    const auto body_end = body_offset + body_size;

    struct RawEntry {
        std::uint32_t id{0};
        std::uint32_t name_offset{0};
        std::uint32_t flags{0};
        std::uint32_t data_offset{0};
        std::uint32_t data_size{0};
    };

    std::vector<RawEntry> raw_entries;
    raw_entries.reserve(entry_count);
    std::unordered_set<std::uint32_t> ids;
    ids.reserve(entry_count);
    const auto table_size = static_cast<std::size_t>(table_bytes);
    std::vector<std::uint8_t> table(table_size);
    read_exact(*cnt_metadata_, table_offset, table);

    for (std::uint32_t index = 0; index < entry_count; ++index) {
        const auto* record =
            table.data() + static_cast<std::size_t>(index) * kCntEntrySize;
        RawEntry entry;
        entry.id = read_u32_be(record);
        entry.name_offset = read_u32_be(record + 0x04);
        entry.flags = read_u32_be(record + 0x08);
        entry.data_offset = read_u32_be(record + 0x10);
        entry.data_size = read_u32_be(record + 0x14);

        if (!ids.insert(entry.id).second) {
            cnt_error("duplicate entry IDs are not permitted.");
        }
        if (entry.data_size == 0) {
            if (entry.data_offset > cnt_metadata_->size()) {
                cnt_error("empty entry data offset is outside the CNT segment.");
            }
        } else if (entry.data_offset < body_offset ||
                   !range_fits(entry.data_offset, entry.data_size, body_end)) {
            cnt_error("an entry payload points outside the declared CNT body.");
        }
        raw_entries.push_back(entry);
    }

    const RawEntry* names_entry = nullptr;
    for (const auto& entry : raw_entries) {
        if (entry.id != kEntryNamesId) continue;
        if (names_entry != nullptr) {
            cnt_error("multiple ENTRY_NAMES records were found.");
        }
        names_entry = &entry;
    }

    std::vector<std::uint8_t> names;
    if (names_entry != nullptr && names_entry->data_size != 0 &&
        (names_entry->flags & kEncryptedEntryFlag) == 0) {
        if (names_entry->data_size > kMaximumEntryNamesSize) {
            cnt_error("ENTRY_NAMES exceeds the 16 MiB metadata limit.");
        }
        names.resize(names_entry->data_size);
        read_exact(*cnt_metadata_, names_entry->data_offset, names);
    }

    entries_.clear();
    id_to_path_.clear();
    std::uint64_t next_id = 1;

    const auto ensure_parent_directories = [&](
        const std::string& file_path) {
        std::vector<std::string> directories;
        auto parent = parent_path(file_path);
        while (!parent.empty()) {
            directories.push_back(parent);
            parent = parent_path(parent);
        }
        std::reverse(directories.begin(), directories.end());

        for (const auto& directory : directories) {
            const auto existing = entries_.find(directory);
            if (existing != entries_.end()) {
                if (existing->second.info.kind != PackageEntryKind::Directory) {
                    cnt_error("a file is used as a parent directory: " + directory);
                }
                continue;
            }
            Entry parent_entry;
            parent_entry.info = {
                next_id++, directory, PackageEntryKind::Directory, 0
            };
            id_to_path_.emplace(parent_entry.info.id, directory);
            entries_.emplace(directory, std::move(parent_entry));
        }
    };

    for (const auto& raw : raw_entries) {
        if (raw.id < 0x1000 || raw.id == kEntryNamesId ||
            (raw.flags & kEncryptedEntryFlag) != 0) {
            continue;
        }
        if (raw.data_size > cnt_metadata_->size()) {
            cnt_error("entry size exceeds the CNT segment.");
        }

        std::string declared_name;
        if (raw.name_offset != 0 && !names.empty()) {
            if (raw.name_offset >= names.size()) {
                cnt_error("ENTRY_NAMES offset is outside the name table.");
            }
            const auto begin = names.begin() +
                static_cast<std::ptrdiff_t>(raw.name_offset);
            const auto end = std::find(begin, names.end(), std::uint8_t{0});
            if (end == names.end()) {
                cnt_error("ENTRY_NAMES item is not NUL terminated.");
            }
            declared_name.assign(begin, end);
        }

        std::string name;
        if (raw.id == kParamJsonId) {
            name = "param.json";
        } else if (!declared_name.empty()) {
            name = std::move(declared_name);
        } else {
            // Unnamed auxiliary entries cannot safely be exposed to the guest.
            continue;
        }

        const auto path = cnt_application_path(std::move(name));
        ensure_parent_directories(path);
        if (entries_.contains(path)) {
            cnt_error("duplicate application path: " + path);
        }

        Entry entry;
        entry.info = {
            next_id++,
            path,
            PackageEntryKind::File,
            raw.data_size
        };
        entry.data_offset = raw.data_offset;
        id_to_path_.emplace(entry.info.id, path);
        entries_.emplace(path, std::move(entry));
    }

    std::vector<PackageEntryInfo> index;
    index.reserve(entries_.size());
    for (const auto& item : entries_) index.push_back(item.second.info);
    const auto validation = validate_package_index(index);
    if (!validation.valid) {
        cnt_error("resolved application index failed validation: " +
                  validation.detail);
    }
}

std::optional<PackageEntryInfo> CntPackageFilesystem::stat(
    const std::string_view relative_path) const {
    if (!is_safe_package_relative_path(relative_path, true)) {
        throw std::invalid_argument("CNT path is not a safe relative path.");
    }

    if (relative_path.empty()) {
        return PackageEntryInfo{0, "", PackageEntryKind::Directory, 0};
    }
    const auto exact = entries_.find(std::string(relative_path));
    if (exact == entries_.end()) return std::nullopt;
    return exact->second.info;
}

std::vector<PackageEntryInfo> CntPackageFilesystem::list(
    const std::string_view relative_directory) const {
    if (!is_safe_package_relative_path(relative_directory, true)) {
        throw std::invalid_argument("CNT directory path is not safe.");
    }
    const auto directory_info = stat(relative_directory);
    if (!directory_info ||
        directory_info->kind != PackageEntryKind::Directory) {
        throw PackageFilesystemError("CNT path is not a directory.");
    }

    std::vector<PackageEntryInfo> result;
    for (const auto& item : entries_) {
        if (parent_path(item.first) == relative_directory) {
            result.push_back(item.second.info);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.path < right.path;
    });
    return result;
}

std::size_t CntPackageFilesystem::read_at(
    const std::uint64_t entry_id,
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) const {
    if (destination.empty()) return 0;
    const auto path = id_to_path_.find(entry_id);
    if (path == id_to_path_.end()) {
        throw PackageFilesystemError("CNT entry ID is unknown.");
    }
    const auto entry = entries_.find(path->second);
    if (entry == entries_.end() ||
        entry->second.info.kind != PackageEntryKind::File) {
        throw PackageFilesystemError(
            "CNT entry ID does not identify a regular file.");
    }
    if (offset >= entry->second.info.size) return 0;

    const auto available = entry->second.info.size - offset;
    const auto count = static_cast<std::size_t>(
        std::min<std::uint64_t>(available, destination.size()));
    const auto obtained = cnt_metadata_->read_at(
        entry->second.data_offset + offset,
        destination.first(count));
    if (obtained > count) {
        throw PackageFilesystemError("CNT byte source returned too many bytes.");
    }
    return obtained;
}

std::shared_ptr<OverlayPackageFileSystem>
OverlayPackageFileSystem::compose(
    std::shared_ptr<const IReadOnlyPackageFileSystem> primary,
    std::shared_ptr<const IReadOnlyPackageFileSystem> auxiliary) {
    if (!primary) {
        throw std::invalid_argument("Package overlay requires a primary filesystem.");
    }
    auto result = std::shared_ptr<OverlayPackageFileSystem>(
        new OverlayPackageFileSystem());
    result->entries_.emplace(
        "", PackageEntryInfo{0, "", PackageEntryKind::Directory, 0});
    result->add_tree(primary, true);
    if (auxiliary) result->add_tree(auxiliary, false);

    std::vector<PackageEntryInfo> index;
    index.reserve(result->entries_.size() > 0
        ? result->entries_.size() - 1 : 0);
    for (const auto& item : result->entries_) {
        if (!item.first.empty()) index.push_back(item.second);
    }
    const auto validation = validate_package_index(index);
    if (!validation.valid) {
        throw PackageFilesystemError(
            "Merged application index failed validation: " +
            validation.detail);
    }
    return result;
}

void OverlayPackageFileSystem::add_tree(
    const std::shared_ptr<const IReadOnlyPackageFileSystem>& filesystem,
    const bool primary_source) {
    const auto root = filesystem->stat("");
    if (!root || root->kind != PackageEntryKind::Directory) {
        throw PackageFilesystemError(
            "A filesystem overlay source does not expose a virtual root directory.");
    }

    struct PendingDirectory {
        std::string path;
        std::size_t depth{0};
    };
    std::vector<PendingDirectory> pending{{"", 0}};
    std::unordered_set<std::string> visited;
    std::unordered_set<std::string> current_paths;

    while (!pending.empty()) {
        auto current = std::move(pending.back());
        pending.pop_back();
        if (current.depth > kMaximumMergedDepth) {
            throw PackageFilesystemError(
                "Merged application tree exceeds the 128-level depth limit.");
        }
        if (!visited.insert(current.path).second) {
            throw PackageFilesystemError(
                "A filesystem overlay source returned a directory cycle.");
        }

        const auto children = filesystem->list(current.path);
        for (const auto& child : children) {
            if (!is_safe_package_relative_path(child.path) ||
                parent_path(child.path) != current.path) {
                throw PackageFilesystemError(
                    "A filesystem overlay source returned a non-canonical direct child.");
            }
            if (!current_paths.insert(child.path).second) {
                throw PackageFilesystemError(
                    "A filesystem overlay source returned duplicate paths.");
            }
            if (entries_.size() >= kMaximumMergedEntries) {
                throw PackageFilesystemError(
                    "Merged application tree exceeds the 500,000-entry limit.");
            }

            const auto existing = entries_.find(child.path);
            if (existing != entries_.end()) {
                if (existing->second.kind != child.kind) {
                    throw PackageFilesystemError(
                        "CNT/PFS overlay file-directory type conflict at " +
                        child.path);
                }
                if (child.kind == PackageEntryKind::File) {
                    if (primary_source) {
                        throw PackageFilesystemError(
                            "Primary filesystem contains duplicate file path " +
                            child.path);
                    }
                    // Primary application content wins over an auxiliary CNT
                    // entry with the same path. Its bytes remain in the
                    // primary filesystem's original backing source.
                    continue;
                }
            } else {
                PackageEntryInfo merged{
                    next_entry_id_++,
                    child.path,
                    child.kind,
                    child.kind == PackageEntryKind::Directory ? 0 : child.size
                };
                entries_.emplace(child.path, merged);
                if (child.kind == PackageEntryKind::File) {
                    backing_.emplace(
                        merged.id,
                        Backing{filesystem, child.id});
                }
            }

            if (child.kind == PackageEntryKind::Directory) {
                pending.push_back({child.path, current.depth + 1});
            }
        }
    }
}

std::optional<PackageEntryInfo> OverlayPackageFileSystem::stat(
    const std::string_view relative_path) const {
    if (!is_safe_package_relative_path(relative_path, true)) {
        throw std::invalid_argument(
            "Merged package lookup path is not a safe relative path.");
    }
    const auto found = entries_.find(std::string(relative_path));
    if (found == entries_.end()) return std::nullopt;
    return found->second;
}

std::vector<PackageEntryInfo> OverlayPackageFileSystem::list(
    const std::string_view relative_directory) const {
    if (!is_safe_package_relative_path(relative_directory, true)) {
        throw std::invalid_argument(
            "Merged package directory path is not safe.");
    }
    const auto directory = entries_.find(std::string(relative_directory));
    if (directory == entries_.end() ||
        directory->second.kind != PackageEntryKind::Directory) {
        throw PackageFilesystemError(
            "Merged package path is not a directory.");
    }

    std::vector<PackageEntryInfo> result;
    for (const auto& item : entries_) {
        if (item.first.empty()) continue;
        if (parent_path(item.first) == relative_directory) {
            result.push_back(item.second);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        return left.path < right.path;
    });
    return result;
}

std::size_t OverlayPackageFileSystem::read_at(
    const std::uint64_t entry_id,
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) const {
    if (destination.empty()) return 0;
    const auto backing = backing_.find(entry_id);
    if (backing == backing_.end()) {
        throw PackageFilesystemError(
            "Merged package entry ID does not identify a readable file.");
    }
    const auto count = backing->second.filesystem->read_at(
        backing->second.source_entry_id, offset, destination);
    if (count > destination.size()) {
        throw PackageFilesystemError(
            "Underlying overlay filesystem returned too many bytes.");
    }
    return count;
}

} // namespace abrj
