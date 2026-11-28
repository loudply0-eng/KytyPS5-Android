#pragma once

#include "abrj/byte_source.hpp"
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

// Exposes unencrypted, named application entries from an embedded CNT
// metadata container. Payload bytes stay in the CNT source and are read by
// offset; ENTRY_NAMES is bounded metadata and is the only table materialized.
class CntPackageFilesystem final : public IReadOnlyPackageFileSystem {
public:
    [[nodiscard]] static std::shared_ptr<CntPackageFilesystem> mount(
        std::shared_ptr<const IReadOnlyByteSource> cnt_metadata);

    [[nodiscard]] std::optional<PackageEntryInfo> stat(
        std::string_view relative_path) const override;

    [[nodiscard]] std::vector<PackageEntryInfo> list(
        std::string_view relative_directory) const override;

    [[nodiscard]] std::size_t read_at(
        std::uint64_t entry_id,
        std::uint64_t offset,
        std::span<std::uint8_t> destination) const override;

private:
    struct Entry {
        PackageEntryInfo info;
        std::uint64_t data_offset{0};
    };

    explicit CntPackageFilesystem(
        std::shared_ptr<const IReadOnlyByteSource> cnt_metadata);

    void initialize();

    std::shared_ptr<const IReadOnlyByteSource> cnt_metadata_;
    std::unordered_map<std::string, Entry> entries_;
    std::unordered_map<std::uint64_t, std::string> id_to_path_;
};

// Combines a primary application tree with an auxiliary metadata filesystem.
// Primary files win when both sources provide the same file path. Matching
// directories are merged. A file/directory type conflict is rejected. All
// reads are dispatched to the original source filesystem; this wrapper does
// not materialize any payload data.
class OverlayPackageFileSystem final : public IReadOnlyPackageFileSystem {
public:
    [[nodiscard]] static std::shared_ptr<OverlayPackageFileSystem> compose(
        std::shared_ptr<const IReadOnlyPackageFileSystem> primary,
        std::shared_ptr<const IReadOnlyPackageFileSystem> auxiliary);

    [[nodiscard]] std::optional<PackageEntryInfo> stat(
        std::string_view relative_path) const override;

    [[nodiscard]] std::vector<PackageEntryInfo> list(
        std::string_view relative_directory) const override;

    [[nodiscard]] std::size_t read_at(
        std::uint64_t entry_id,
        std::uint64_t offset,
        std::span<std::uint8_t> destination) const override;

private:
    struct Backing {
        std::shared_ptr<const IReadOnlyPackageFileSystem> filesystem;
        std::uint64_t source_entry_id{0};
    };

    OverlayPackageFileSystem() = default;

    void add_tree(
        const std::shared_ptr<const IReadOnlyPackageFileSystem>& filesystem,
        bool primary_source);

    std::unordered_map<std::string, PackageEntryInfo> entries_;
    std::unordered_map<std::uint64_t, Backing> backing_;
    std::uint64_t next_entry_id_{1};
};

} // namespace abrj
