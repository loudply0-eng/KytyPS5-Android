#include "abrj/package_filesystem.hpp"

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include <span>
#include <string_view>
namespace abrj {
namespace {

bool valid_utf8(std::string_view value) noexcept {
    std::size_t index = 0;
    while (index < value.size()) {
        const auto first = static_cast<unsigned char>(value[index]);
        if (first <= 0x7f) {
            ++index;
            continue;
        }

        std::size_t continuation_count = 0;
        std::uint32_t code_point = 0;
        if (first >= 0xc2 && first <= 0xdf) {
            continuation_count = 1;
            code_point = first & 0x1f;
        } else if (first >= 0xe0 && first <= 0xef) {
            continuation_count = 2;
            code_point = first & 0x0f;
        } else if (first >= 0xf0 && first <= 0xf4) {
            continuation_count = 3;
            code_point = first & 0x07;
        } else {
            return false;
        }

        if (continuation_count > value.size() - index - 1) return false;
        for (std::size_t offset = 1; offset <= continuation_count; ++offset) {
            const auto next = static_cast<unsigned char>(value[index + offset]);
            if ((next & 0xc0) != 0x80) return false;
            code_point = (code_point << 6) | (next & 0x3f);
        }

        if ((continuation_count == 2 && code_point < 0x800) ||
            (continuation_count == 3 && code_point < 0x10000) ||
            (code_point >= 0xd800 && code_point <= 0xdfff) ||
            code_point > 0x10ffff) {
            return false;
        }
        index += continuation_count + 1;
    }
    return true;
}

} // namespace

bool is_safe_package_relative_path(
    const std::string_view path,
    const bool allow_root) noexcept {
    if (path.empty()) return allow_root;
    if (path.front() == '/' || path.back() == '/' || !valid_utf8(path)) {
        return false;
    }

    std::size_t component_start = 0;
    for (std::size_t index = 0; index <= path.size(); ++index) {
        if (index < path.size()) {
            const auto byte = static_cast<unsigned char>(path[index]);
            if (byte == '\\' || byte == ':' || byte == 0 ||
                byte < 0x20 || byte == 0x7f) {
                return false;
            }
        }

        if (index != path.size() && path[index] != '/') continue;
        const auto component = path.substr(component_start, index - component_start);
        if (component.empty() || component == "." || component == "..") {
            return false;
        }
        component_start = index + 1;
    }
    return true;
}

PackageIndexValidation validate_package_index(
    const std::span<const PackageEntryInfo> entries) {
    std::unordered_map<std::string, const PackageEntryInfo*> by_path;
    std::unordered_set<std::uint64_t> ids;
    by_path.reserve(entries.size());
    ids.reserve(entries.size());

    const auto fold_ascii = [](std::string_view path) {
        std::string folded(path);
        for (auto& character : folded) {
            const auto byte = static_cast<unsigned char>(character);
            if (byte >= 'A' && byte <= 'Z') {
                character = static_cast<char>(byte + ('a' - 'A'));
            }
        }
        return folded;
    };

    for (const auto& entry : entries) {
        if (!is_safe_package_relative_path(entry.path)) {
            return {false, "Package index contains an unsafe or non-canonical path."};
        }
        if (entry.kind != PackageEntryKind::File &&
            entry.kind != PackageEntryKind::Directory) {
            return {false, "Package index contains an unknown entry type."};
        }
        if (entry.kind == PackageEntryKind::Directory && entry.size != 0) {
            return {false, "Package directory has a non-zero data size."};
        }
        if (!ids.insert(entry.id).second) {
            return {false, "Package index contains a duplicate entry ID."};
        }
        if (!by_path.emplace(fold_ascii(entry.path), &entry).second) {
            return {false, "Package index contains duplicate or case-colliding paths."};
        }
    }

    for (const auto& entry : entries) {
        std::size_t separator = entry.path.find('/');
        while (separator != std::string::npos) {
            const auto parent = fold_ascii(
                std::string_view(entry.path).substr(0, separator));
            const auto found = by_path.find(parent);
            if (found != by_path.end() &&
                found->second->kind != PackageEntryKind::Directory) {
                return {false, "A package file is used as a parent directory."};
            }
            separator = entry.path.find('/', separator + 1);
        }
    }

    return {true, "Package index paths, IDs, and parent relationships are valid."};
}

PackageReadBudget::Lease::Lease(
    std::shared_ptr<State> state,
    const std::uint64_t bytes) noexcept
    : state_(std::move(state)), bytes_(bytes) {}

PackageReadBudget::Lease::~Lease() {
    release();
}

PackageReadBudget::Lease::Lease(Lease&& other) noexcept
    : state_(std::move(other.state_)), bytes_(std::exchange(other.bytes_, 0)) {}

PackageReadBudget::Lease& PackageReadBudget::Lease::operator=(Lease&& other) noexcept {
    if (this == &other) return *this;
    release();
    state_ = std::move(other.state_);
    bytes_ = std::exchange(other.bytes_, 0);
    return *this;
}

void PackageReadBudget::Lease::release() noexcept {
    if (state_ && bytes_ != 0) {
        state_->used.fetch_sub(bytes_, std::memory_order_acq_rel);
    }
    bytes_ = 0;
    state_.reset();
}

PackageReadBudget::PackageReadBudget(const std::uint64_t maximum_bytes)
    : state_(std::make_shared<State>(maximum_bytes)) {}

PackageReadBudget::Lease PackageReadBudget::reserve(const std::uint64_t bytes) {
    auto current = state_->used.load(std::memory_order_acquire);
    for (;;) {
        if (current > state_->limit || bytes > state_->limit - current) {
            throw std::length_error("Package input exceeds the aggregate in-memory budget.");
        }
        if (state_->used.compare_exchange_weak(
                current,
                current + bytes,
                std::memory_order_acq_rel,
                std::memory_order_acquire)) {
            return Lease(state_, bytes);
        }
    }
}

std::uint64_t PackageReadBudget::used() const noexcept {
    return state_->used.load(std::memory_order_acquire);
}

std::uint64_t PackageReadBudget::limit() const noexcept {
    return state_->limit;
}

PackageFileBuffer read_package_file(
    const IReadOnlyPackageFileSystem& filesystem,
    const std::string_view relative_path,
    const std::uint64_t maximum_file_bytes,
    PackageReadBudget& budget,
    const std::size_t read_chunk_bytes) {
    if (!is_safe_package_relative_path(relative_path)) {
        throw std::invalid_argument("Package file path is not a safe canonical relative path.");
    }
    if (read_chunk_bytes == 0) {
        throw std::invalid_argument("Package read chunk size must be greater than zero.");
    }

    const auto entry = filesystem.stat(relative_path);
    if (!entry) {
        throw PackageFilesystemError("Package file was not found: " + std::string(relative_path));
    }
    if (entry->path != relative_path ||
        !is_safe_package_relative_path(entry->path) ||
        entry->kind != PackageEntryKind::File) {
        throw PackageFilesystemError("Package path does not identify a canonical regular file.");
    }
    if (entry->size > maximum_file_bytes) {
        throw std::length_error("Package file exceeds the configured per-file memory limit.");
    }
    if (entry->size > static_cast<std::uint64_t>(
            (std::numeric_limits<std::size_t>::max)())) {
        throw std::length_error("Package file is too large for this host process.");
    }

    auto reservation = budget.reserve(entry->size);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(entry->size));
    std::uint64_t completed = 0;
    while (completed < entry->size) {
        const auto remaining = entry->size - completed;
        const auto requested = static_cast<std::size_t>(
            std::min<std::uint64_t>(remaining, read_chunk_bytes));
        auto destination = std::span<std::uint8_t>(
            bytes.data() + static_cast<std::size_t>(completed), requested);
        const auto obtained = filesystem.read_at(entry->id, completed, destination);
        if (obtained > requested) {
            throw PackageFilesystemError("Package reader returned more bytes than requested.");
        }
        if (obtained == 0) {
            throw PackageFilesystemError("Package file ended before its indexed size.");
        }
        completed += obtained;
    }

    return PackageFileBuffer(std::move(reservation), std::move(bytes));
}

} // namespace abrj
