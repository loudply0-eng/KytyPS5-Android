#pragma once

#include "abrj/byte_source.hpp"

#include <cstdint>
#include <memory>

namespace abrj {

struct FihPackageMetadata {
    std::uint16_t format_version{0};
    bool finalized_retail{false};
    std::uint64_t pfs_offset{0};
    std::uint64_t pfs_size{0};
    std::uint64_t superblock_offset{0};
    std::uint64_t cnt_offset{0};
    std::uint64_t cnt_size{0};
    bool pfs_header_valid{false};
    bool pfs_encrypted{false};
    std::uint64_t pfs_version{0};
    std::uint64_t pfs_magic{0};
    std::uint32_t pfs_block_size{0};
    std::uint16_t pfs_mode{0};
};

// A validated, read-only view of the outer FIH container. PFS and CNT are
// exposed as bounded slices of the original package; no segment is copied,
// extracted or decrypted. Retail/submitted PFS contents remain opaque unless
// the caller has a separately authorized and verified decryption path.
struct FihPackageView {
    FihPackageMetadata metadata;
    std::shared_ptr<const IReadOnlyByteSource> package;
    std::shared_ptr<const IReadOnlyByteSource> outer_pfs;
    std::shared_ptr<const IReadOnlyByteSource> cnt_metadata;
};

// Accepts only FIH v3 with known debug (0x00) or retail/submitted (0x80)
// markers, valid segment geometry and bounded source ranges. Debug FIH must
// contain a readable PFS superblock and CNT header. Retail FIH may have an
// encrypted PFS and an absent CNT segment.
[[nodiscard]] FihPackageView open_fih_package(
    std::shared_ptr<const IReadOnlyByteSource> package);

} // namespace abrj
