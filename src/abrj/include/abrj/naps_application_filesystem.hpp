#pragma once

#include "abrj/cnt_filesystem.hpp"
#include "abrj/naps_layout_reader.hpp"
#include "abrj/naps_outer_package.hpp"
#include "abrj/package_filesystem.hpp"

#include <cstdint>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace abrj {

// The NAPS inner application tree uses a special 0xA8-byte inode table and
// "uroot" directory convention. It is not the ordinary PFS S64/D32 inode
// layout, so it is parsed by this adapter rather than PfsFilesystem.
class NapsApplicationFilesystem final : public IReadOnlyPackageFileSystem {
public:
    [[nodiscard]] static std::shared_ptr<NapsApplicationFilesystem> mount(
        std::shared_ptr<NapsLayoutReader> logical_image);

    [[nodiscard]] std::optional<PackageEntryInfo> stat(
        std::string_view relative_path) const override;

    [[nodiscard]] std::vector<PackageEntryInfo> list(
        std::string_view relative_directory) const override;

    [[nodiscard]] std::size_t read_at(
        std::uint64_t entry_id,
        std::uint64_t offset,
        std::span<std::uint8_t> destination) const override;

    // Throws when any indexed application file needs a NAPS decoder that
    // is not present. This is a metadata-only preflight for launch candidates.
    void require_directly_readable_files() const;

private:
    struct Node {
        std::uint16_t mode{0};
        std::uint64_t size{0};
        std::uint64_t logical_offset{0};
        bool directory{false};
        bool regular_file{false};
    };

    struct Entry {
        PackageEntryInfo info;
        std::uint64_t logical_offset{0};
    };

    explicit NapsApplicationFilesystem(
        std::shared_ptr<NapsLayoutReader> logical_image);

    void initialize();
    [[nodiscard]] std::vector<std::uint8_t> read_logical(
        std::uint64_t offset,
        std::size_t length) const;
    void enumerate_directory(
        std::uint32_t inode,
        const std::string& prefix,
        bool inside_uroot,
        std::size_t depth,
        std::vector<bool>& visited);

    std::shared_ptr<NapsLayoutReader> logical_image_;
    std::uint64_t metadata_base_{0};
    std::vector<Node> nodes_;
    std::uint64_t next_entry_id_{1};
    std::uint64_t indexed_directory_bytes_{0};
    std::size_t indexed_directory_records_{0};
    std::unordered_map<std::string, Entry> entries_;
    std::unordered_map<std::uint64_t, std::string> id_to_path_;
};

struct NapsApplicationMount {
    NapsOuterPackageView outer;
    std::shared_ptr<NapsLayoutReader> logical_image;
    std::shared_ptr<NapsApplicationFilesystem> application_filesystem;
    std::shared_ptr<CntPackageFilesystem> cnt_filesystem;
    std::shared_ptr<OverlayPackageFileSystem> filesystem;
};

// Opens a supported, structurally-readable NAPS FIH package through the
// original file, parses its logical block map, then exposes the "uroot"
// application tree as a read-only /app0-compatible filesystem. Compressed
// Kraken blocks require an externally supplied verified decoder.
[[nodiscard]] NapsApplicationMount mount_naps_application_package(
    std::shared_ptr<const IReadOnlyByteSource> package,
    std::shared_ptr<const INapsBlockDecoder> decoder = {});

} // namespace abrj
