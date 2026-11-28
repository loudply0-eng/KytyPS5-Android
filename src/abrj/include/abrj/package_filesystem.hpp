#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace abrj {

enum class PackageEntryKind : std::uint8_t {
    File,
    Directory
};

// Paths are canonical, UTF-8, package-relative paths using '/' separators.
// The empty path names the virtual application root and is valid only for
// stat/list directory operations. Entry IDs are opaque and stable for the
// lifetime of the filesystem instance.
struct PackageEntryInfo {
    std::uint64_t id{0};
    std::string path;
    PackageEntryKind kind{PackageEntryKind::File};
    std::uint64_t size{0};
};

class PackageFilesystemError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// This interface deliberately has no write method. Implementations expose a
// read-only virtual application tree backed by the original package. All
// const operations may be called concurrently; implementations must keep
// returned entry IDs valid until the filesystem is destroyed.
//
// stat/list/read_at must reject unsafe paths and invalid entry IDs. read_at
// returns the number of bytes produced, returns zero at/after EOF, and may
// return a short positive read. It must never write beyond the supplied span.
class IReadOnlyPackageFileSystem {
public:
    virtual ~IReadOnlyPackageFileSystem() = default;

    [[nodiscard]] virtual std::optional<PackageEntryInfo> stat(
        std::string_view relative_path) const = 0;

    // Returns direct children only. Pass an empty path for the virtual root.
    [[nodiscard]] virtual std::vector<PackageEntryInfo> list(
        std::string_view relative_directory) const = 0;

    [[nodiscard]] virtual std::size_t read_at(
        std::uint64_t entry_id,
        std::uint64_t offset,
        std::span<std::uint8_t> destination) const = 0;
};

// Reject absolute paths, traversal, empty path components, alternate Windows
// separators and drive/ADS syntax. Empty path is accepted only when allow_root
// is true. The helper does not access the host filesystem.
[[nodiscard]] bool is_safe_package_relative_path(
    std::string_view path,
    bool allow_root = false) noexcept;

struct PackageIndexValidation {
    bool valid{false};
    std::string detail;
};

// Validates an immutable virtual file index before it is exposed to either
// backend. Parent directories may be implicit, but an indexed file may never
// be used as a parent. ASCII case-fold collisions are rejected because the
// AnyPS5-derived path layer resolves components case-insensitively.
[[nodiscard]] PackageIndexValidation validate_package_index(
    std::span<const PackageEntryInfo> entries);

class PackageReadBudget final {
private:
    struct State {
        explicit State(std::uint64_t maximum) : limit(maximum) {}
        const std::uint64_t limit;
        std::atomic<std::uint64_t> used{0};
    };

public:
    class Lease final {
    public:
        Lease() = default;
        ~Lease();

        Lease(const Lease&) = delete;
        Lease& operator=(const Lease&) = delete;
        Lease(Lease&& other) noexcept;
        Lease& operator=(Lease&& other) noexcept;

        [[nodiscard]] std::uint64_t bytes() const noexcept { return bytes_; }

    private:
        friend class PackageReadBudget;
        Lease(std::shared_ptr<State> state, std::uint64_t bytes) noexcept;
        void release() noexcept;

        std::shared_ptr<State> state_;
        std::uint64_t bytes_{0};
    };

    explicit PackageReadBudget(std::uint64_t maximum_bytes);

    // Reserves bytes atomically. The returned lease releases the reservation
    // when destroyed, so the budget tracks simultaneously retained buffers.
    [[nodiscard]] Lease reserve(std::uint64_t bytes);

    [[nodiscard]] std::uint64_t used() const noexcept;
    [[nodiscard]] std::uint64_t limit() const noexcept;

private:
    std::shared_ptr<State> state_;
};

// The lease is declared before bytes so the byte vector is destroyed first;
// the budget remains reserved for the complete lifetime of the allocation.
struct PackageFileBuffer {
    PackageReadBudget::Lease reservation;
    std::vector<std::uint8_t> bytes;

    PackageFileBuffer(
        PackageReadBudget::Lease lease,
        std::vector<std::uint8_t> data) noexcept
        : reservation(std::move(lease)), bytes(std::move(data)) {}

    PackageFileBuffer(const PackageFileBuffer&) = delete;
    PackageFileBuffer& operator=(const PackageFileBuffer&) = delete;
    PackageFileBuffer(PackageFileBuffer&&) noexcept = default;
    PackageFileBuffer& operator=(PackageFileBuffer&& other) noexcept {
        if (this == &other) return *this;
        // Release the old allocation before releasing its reservation.
        bytes = std::move(other.bytes);
        reservation = std::move(other.reservation);
        return *this;
    }
};

// Reads one complete regular file into memory for consumers such as AnyPS5's
// current relinker API. Both the per-file ceiling and aggregate live-memory
// budget are checked before allocation. The package itself is never copied.
[[nodiscard]] PackageFileBuffer read_package_file(
    const IReadOnlyPackageFileSystem& filesystem,
    std::string_view relative_path,
    std::uint64_t maximum_file_bytes,
    PackageReadBudget& budget,
    std::size_t read_chunk_bytes = 1024 * 1024);

} // namespace abrj
