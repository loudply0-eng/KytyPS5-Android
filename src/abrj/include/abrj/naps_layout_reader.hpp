#pragma once

#include "abrj/byte_source.hpp"

#include <atomic>
#include <cstdint>
#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace abrj {

// NAPS STD CBlockInfo records contain 3-bit Even and Odd codec selectors.
// The Kraken stream flags use selector bits 1 and 2; bit 0 is not part of
// the decoder's sub-chunk mode. Keep this mapping explicit and unit-tested.
[[nodiscard]] constexpr std::uint8_t naps_kraken_codec_flags(
    const std::uint8_t even_selector,
    const std::uint8_t odd_selector) noexcept {
    return static_cast<std::uint8_t>(
        ((even_selector & 0x06u) >> 1) |
        ((odd_selector & 0x06u) << 3));
}

// Optional adapter for a legally available, verified Kraken/Oodle decoder.
// No proprietary decoder is bundled by ABRJ. The provider must fill exactly
// the requested logical block/segment (up to 256 KiB) or return false.
// Calls may occur concurrently from independent app0 reads; implementations
// must be thread-safe or provide their own serialization.
class INapsBlockDecoder {
public:
    virtual ~INapsBlockDecoder() = default;
    [[nodiscard]] virtual bool decode_kraken_block(
        std::span<const std::uint8_t> encoded,
        std::uint8_t codec_flags,
        std::uint32_t even_length,
        std::span<std::uint8_t> decoded_output) const = 0;
};

class NapsLayoutReader final
    : public std::enable_shared_from_this<NapsLayoutReader> {
public:
    [[nodiscard]] static std::shared_ptr<NapsLayoutReader> open(
        std::shared_ptr<const IReadOnlyByteSource> inner_image,
        std::shared_ptr<const IReadOnlyByteSource> layout_file,
        std::shared_ptr<const INapsBlockDecoder> decoder = {});

    [[nodiscard]] std::uint64_t logical_size() const noexcept;
    [[nodiscard]] std::uint64_t inner_image_size() const noexcept;
    [[nodiscard]] std::uint32_t logical_block_count() const noexcept;

    // Read ranges in the NAPS logical image. Only the requested 256 KiB
    // logical blocks are fetched; raw blocks are read from the original image,
    // while compressed blocks require the supplied decoder provider.
    [[nodiscard]] std::size_t read_logical_at(
        std::uint64_t offset,
        std::span<std::uint8_t> destination) const;

    // Read one file using its initial UOffset selector. Later 256 KiB file
    // blocks follow the ordered data-CBlock stream; a compact non-Run index
    // permits direct ordinal seeks without reading earlier payload blocks.
    // This path is distinct from read_logical_at(), which serves metadata.
    // Checks all data CBlocks for one application file using layout metadata
    // only. Returns false when any range requires the injected Kraken decoder
    // or cannot be mapped as a complete verbatim range. No file payload bytes
    // are read by this preflight.
    [[nodiscard]] bool can_read_file_without_decoder(
        std::uint64_t file_logical_offset,
        std::uint64_t file_size) const;

    [[nodiscard]] std::size_t read_file_at(
        std::uint64_t file_logical_offset,
        std::uint64_t file_size,
        std::uint64_t file_offset,
        std::span<std::uint8_t> destination) const;

    // Locate the inner PS5 PFS superblock among the layout's aligned file
    // boundaries, trying the supported run-base addressing modes.
    [[nodiscard]] std::uint64_t probe_inner_pfs_superblock() const;

    // Returns a read-only metadata view beginning at the detected inner PFS
    // superblock. This view resolves U2C metadata blocks only; application
    // file payloads must use read_file_at() and their UOffset selectors.
    [[nodiscard]] std::shared_ptr<const IReadOnlyByteSource>
    open_inner_metadata_view() const;

private:
    struct CBlock {
        std::uint64_t bits{0};
        std::uint8_t extra{0};

        [[nodiscard]] bool run() const noexcept;
        [[nodiscard]] std::uint32_t c_offset() const noexcept;
        [[nodiscard]] std::uint32_t u_offset() const noexcept;
        [[nodiscard]] std::uint32_t even_length() const noexcept;
        [[nodiscard]] std::uint8_t codec_flags() const noexcept;
        [[nodiscard]] std::uint64_t run_start() const noexcept;
        [[nodiscard]] std::uint64_t tweak() const noexcept;
        [[nodiscard]] std::uint64_t high_base() const noexcept;
        [[nodiscard]] std::uint64_t tweak_wide() const noexcept;
        [[nodiscard]] std::uint64_t tweak_extended19() const noexcept;
    };

    NapsLayoutReader(
        std::shared_ptr<const IReadOnlyByteSource> inner_image,
        std::shared_ptr<const IReadOnlyByteSource> layout_file,
        std::shared_ptr<const INapsBlockDecoder> decoder);

    void initialize();
    void locate_tables();
    [[nodiscard]] bool u2c_consistent() const;
    [[nodiscard]] bool cblocks_consistent(bool& monotone) const;
    [[nodiscard]] CBlock cblock(std::uint32_t index) const;
    [[nodiscard]] std::uint32_t u2c(std::uint32_t block) const;
    [[nodiscard]] std::uint64_t disk_offset(std::uint32_t index) const;
    [[nodiscard]] std::uint32_t find_first_file_block(std::uint64_t file_offset) const;
    [[nodiscard]] std::vector<std::uint8_t> decode_cblock(
        std::uint32_t index,
        std::uint32_t logical_length) const;
    [[nodiscard]] std::shared_ptr<const std::vector<std::uint8_t>>
    logical_block(std::uint32_t block) const;

    std::shared_ptr<const IReadOnlyByteSource> inner_image_;
    std::shared_ptr<const IReadOnlyByteSource> layout_source_;
    std::shared_ptr<const INapsBlockDecoder> decoder_;
    std::vector<std::uint8_t> layout_;

    std::uint32_t file_count_{0};
    std::uint32_t logical_block_count_{0};
    std::uint32_t compressed_block_count_{0};
    std::uint32_t file_index_start_{0};
    std::uint32_t u2c_start_{0};
    std::uint32_t cblock_start_{0};
    std::uint64_t logical_size_{0};
    std::vector<std::uint64_t> boundaries_;
    // Ordered data-only CBlock ordinals; Run markers are deliberately omitted.
    std::vector<std::uint32_t> data_cblock_indices_;
    mutable std::atomic<int> base_mode_{0};

    mutable std::mutex cache_mutex_;
    mutable std::unordered_map<
        std::uint32_t,
        std::shared_ptr<const std::vector<std::uint8_t>>> cache_;
    mutable std::deque<std::uint32_t> cache_order_;
};

} // namespace abrj
