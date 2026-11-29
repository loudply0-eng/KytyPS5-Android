#include "abrj/naps_layout_reader.hpp"

#include "abrj/package_filesystem.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <functional>
#include <iterator>
#include <limits>
#include <span>
#include <string>
#include <utility>

namespace abrj {
namespace {

constexpr std::uint64_t kNapsBlockSize = 0x40000;
constexpr std::uint64_t kMaximumLayoutBytes = 64 * 1024 * 1024;
constexpr std::uint32_t kMaximumFileCount = 1'000'000;
constexpr std::uint32_t kMaximumLogicalBlocks = 0x00ffffff;
constexpr std::uint32_t kMaximumCBlocks = 0x00ffffff + 2;
constexpr std::size_t kCacheBlocks = 16;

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
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 8; ++index) {
        value |= static_cast<std::uint64_t>(bytes[index]) << (index * 8);
    }
    return value;
}

std::uint64_t read_u40_le(const std::uint8_t* bytes) {
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < 5; ++index) {
        value |= static_cast<std::uint64_t>(bytes[index]) << (index * 8);
    }
    return value;
}

[[noreturn]] void naps_error(const std::string& message) {
    throw PackageFilesystemError("Invalid or unsupported NAPS layout: " + message);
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
    std::uint64_t completed = 0;
    while (completed < destination.size()) {
        const auto obtained = source.read_at(
            offset + completed,
            destination.subspan(static_cast<std::size_t>(completed)));
        const auto remaining =
            destination.size() - static_cast<std::size_t>(completed);
        if (obtained == 0) {
            naps_error("underlying image ended before the requested range.");
        }
        if (obtained > remaining) {
            naps_error("underlying image returned more bytes than requested.");
        }
        completed += obtained;
    }
}

std::uint64_t checked_add(
    const std::uint64_t left,
    const std::uint64_t right,
    const char* what) {
    if (right > (std::numeric_limits<std::uint64_t>::max)() - left) {
        naps_error(std::string(what) + " overflows.");
    }
    return left + right;
}

std::uint64_t align_up(const std::uint64_t value, const std::uint64_t alignment) {
    const auto remainder = value % alignment;
    return remainder == 0 ? value : checked_add(value, alignment - remainder, "table alignment");
}

class NapsMetadataByteSource final : public IReadOnlyByteSource {
public:
    NapsMetadataByteSource(
        std::shared_ptr<const NapsLayoutReader> reader,
        const std::uint64_t base,
        const std::uint64_t size)
        : reader_(std::move(reader)), base_(base), size_(size) {}

    [[nodiscard]] std::uint64_t size() const noexcept override {
        return size_;
    }

    [[nodiscard]] std::size_t read_at(
        const std::uint64_t offset,
        const std::span<std::uint8_t> destination) const override {
        if (destination.empty() || offset >= size_) return 0;
        const auto available = size_ - offset;
        const auto wanted = static_cast<std::size_t>(
            std::min<std::uint64_t>(available, destination.size()));
        reader_->read_logical_at(
            base_ + offset, destination.first(wanted));
        return wanted;
    }

private:
    std::shared_ptr<const NapsLayoutReader> reader_;
    std::uint64_t base_{0};
    std::uint64_t size_{0};
};

} // namespace

bool NapsLayoutReader::CBlock::run() const noexcept {
    return (bits & (1ull << 18)) != 0;
}

std::uint32_t NapsLayoutReader::CBlock::c_offset() const noexcept {
    return static_cast<std::uint32_t>(bits & 0x3ffff);
}

std::uint32_t NapsLayoutReader::CBlock::u_offset() const noexcept {
    return static_cast<std::uint32_t>((bits >> 19) & 0x7ffff);
}

std::uint32_t NapsLayoutReader::CBlock::even_length() const noexcept {
    return static_cast<std::uint32_t>(((bits >> 37) & 0x3ffff) / 2 + 1);
}

bool NapsLayoutReader::CBlock::codec_selectors_supported(
    const std::uint32_t logical_length) const noexcept {
    const auto even = static_cast<std::uint8_t>((bits >> 55) & 0x07);
    const auto odd = static_cast<std::uint8_t>((bits >> 58) & 0x07);
    const auto supported = [](const std::uint8_t selector) {
        return selector == 1 || (selector >= 4 && selector <= 7);
    };
    return supported(even) &&
        (logical_length <= 0x20000 || supported(odd));
}

std::uint8_t NapsLayoutReader::CBlock::predictor_flags(
    const std::uint32_t logical_length) const noexcept {
    // NAPS STD CBlock selectors are raw bits 55..57 (Even) and
    // 58..60 (Odd). Translate them to the public newLZ decoder flags:
    // bit 1 = newLZ, bit 0 = delta literals, for each 128 KiB half.
    const auto even = static_cast<std::uint8_t>((bits >> 55) & 0x07);
    const auto odd = static_cast<std::uint8_t>((bits >> 58) & 0x07);
    std::uint8_t flags = 0;
    if ((even & 0x04) != 0) flags |= 0x02;
    if ((even & 0x02) != 0) flags |= 0x01;
    if (logical_length > 0x20000) {
        if ((odd & 0x04) != 0) flags |= 0x20;
        if ((odd & 0x02) != 0) flags |= 0x10;
    }
    return flags;
}

std::uint8_t NapsLayoutReader::CBlock::kde_predictor() const noexcept {
    return static_cast<std::uint8_t>(
        ((extra & 0x07) << 3) | ((bits >> 61) & 0x07));
}

std::uint8_t NapsLayoutReader::CBlock::shuffle_index() const noexcept {
    return static_cast<std::uint8_t>((extra >> 4) & 0x0f);
}

std::uint64_t NapsLayoutReader::CBlock::run_start() const noexcept {
    return ((bits >> 49) & 0x7fff) |
           (static_cast<std::uint64_t>(extra) << 15);
}

std::uint64_t NapsLayoutReader::CBlock::tweak() const noexcept {
    return (bits >> 19) & 0x0fffffff;
}

std::uint64_t NapsLayoutReader::CBlock::high_base() const noexcept {
    return (bits >> 48) << 16;
}

std::uint64_t NapsLayoutReader::CBlock::tweak_wide() const noexcept {
    return ((bits >> 19) & 0x0fffffff) |
           (static_cast<std::uint64_t>(extra) << 28);
}

std::uint64_t NapsLayoutReader::CBlock::tweak_extended19() const noexcept {
    return ((bits >> 19) & 0x7ffff) |
           (static_cast<std::uint64_t>(extra) << 19);
}

NapsLayoutReader::NapsLayoutReader(
    std::shared_ptr<const IReadOnlyByteSource> inner_image,
    std::shared_ptr<const IReadOnlyByteSource> layout_file,
    std::shared_ptr<const INapsBlockDecoder> decoder)
    : inner_image_(std::move(inner_image)),
      layout_source_(std::move(layout_file)),
      decoder_(std::move(decoder)) {}

std::shared_ptr<NapsLayoutReader> NapsLayoutReader::open(
    std::shared_ptr<const IReadOnlyByteSource> inner_image,
    std::shared_ptr<const IReadOnlyByteSource> layout_file,
    std::shared_ptr<const INapsBlockDecoder> decoder) {
    if (!inner_image || !layout_file) {
        throw std::invalid_argument("NAPS reader requires both inner image and layout sources.");
    }
    if (layout_file->size() < 16 ||
        layout_file->size() > kMaximumLayoutBytes ||
        layout_file->size() > static_cast<std::uint64_t>(
            (std::numeric_limits<std::size_t>::max)())) {
        naps_error("layout size is outside the supported 16-byte to 64-MiB range.");
    }

    auto reader = std::shared_ptr<NapsLayoutReader>(
        new NapsLayoutReader(
            std::move(inner_image), std::move(layout_file), std::move(decoder)));
    reader->initialize();
    return reader;
}

void NapsLayoutReader::initialize() {
    layout_.resize(static_cast<std::size_t>(layout_source_->size()));
    read_exact(*layout_source_, 0, layout_);

    const auto first = u64_le(layout_.data());
    const auto second = u64_le(layout_.data() + 8);
    const auto files64 = (first & 0xffffff) + 1;
    const auto logical_blocks64 = (first >> 32) & 0xffffff;
    const auto cblocks64 = ((second >> 24) & 0xffffff) + 2;
    const auto stream_count = second & 0xffffff;
    const auto base_count = (first >> 28) & 0x0f;
    const auto fidx_start64 =
        16ull + stream_count * 8ull + base_count * 8ull;

    if (files64 == 0 || files64 > kMaximumFileCount ||
        logical_blocks64 == 0 ||
        logical_blocks64 > kMaximumLogicalBlocks ||
        cblocks64 < 2 || cblocks64 > kMaximumCBlocks ||
        fidx_start64 > layout_.size()) {
        naps_error("header file/block counts or file-index offset is invalid.");
    }
    file_count_ = static_cast<std::uint32_t>(files64);
    logical_block_count_ = static_cast<std::uint32_t>(logical_blocks64);
    compressed_block_count_ = static_cast<std::uint32_t>(cblocks64);
    file_index_start_ = static_cast<std::uint32_t>(fidx_start64);
    if (logical_block_count_ >
        (std::numeric_limits<std::uint64_t>::max)() / kNapsBlockSize) {
        naps_error("logical NAPS image size overflows.");
    }
    logical_size_ =
        static_cast<std::uint64_t>(logical_block_count_) * kNapsBlockSize;

    if (logical_size_ == 0) {
        naps_error("logical NAPS image size is invalid.");
    }

    locate_tables();

    // Build one compact ordinal index of every data CBlock. A file's
    // UOffset identifies its first data record; later file blocks follow
    // sequentially while Run markers are skipped. This lets random seeks
    // jump to the Nth data record without decoding or scanning prior assets.
    data_cblock_indices_.clear();
    data_cblock_indices_.reserve(compressed_block_count_);
    for (std::uint32_t index = 0;
         index < compressed_block_count_;
         ++index) {
        if (!cblock(index).run()) data_cblock_indices_.push_back(index);
    }

    boundaries_.reserve(file_count_);
    for (std::uint32_t index = 0; index < file_count_; ++index) {
        const auto position = static_cast<std::uint64_t>(file_index_start_) +
                              static_cast<std::uint64_t>(index) * 6;
        if (!range_fits(position, 5, layout_.size())) {
            naps_error("file-index entry exceeds the layout metadata.");
        }
        const auto value = read_u40_le(layout_.data() + position);
        if (value > 0 && value <= logical_size_) {
            boundaries_.push_back(value);
        }
    }
    std::sort(boundaries_.begin(), boundaries_.end());
    boundaries_.erase(
        std::unique(boundaries_.begin(), boundaries_.end()),
        boundaries_.end());
}

NapsLayoutReader::CBlock NapsLayoutReader::cblock(
    const std::uint32_t index) const {
    if (index >= compressed_block_count_) {
        naps_error("compressed block index is outside the CBlock table.");
    }
    const auto position =
        static_cast<std::uint64_t>(cblock_start_) +
        static_cast<std::uint64_t>(index) * 9;
    if (!range_fits(position, 9, layout_.size())) {
        naps_error("CBlock record is outside the layout metadata.");
    }
    return {
        u64_le(layout_.data() + position),
        layout_[static_cast<std::size_t>(position + 8)]
    };
}

std::uint32_t NapsLayoutReader::u2c(
    const std::uint32_t block) const {
    if (block >= logical_block_count_) {
        naps_error("logical block index is outside the U2C table.");
    }
    const auto position =
        static_cast<std::uint64_t>(u2c_start_) +
        static_cast<std::uint64_t>(block / 8) * 10;
    if (!range_fits(position, 10, layout_.size())) {
        naps_error("U2C entry is outside the layout metadata.");
    }

    const auto* entry = layout_.data() + position;
    std::uint32_t index =
        static_cast<std::uint32_t>(entry[0]) |
        (static_cast<std::uint32_t>(entry[1]) << 8) |
        (static_cast<std::uint32_t>(entry[2]) << 16);
    const auto within = block % 8;
    if (within != 0) index += entry[2 + within];
    if (index >= compressed_block_count_) {
        naps_error("U2C entry resolves outside the CBlock table.");
    }
    return index;
}

void NapsLayoutReader::locate_tables() {
    const auto u2c_entries =
        (static_cast<std::uint64_t>(logical_block_count_) + 8) >> 3;
    const std::array<int, 9> extras{1, 0, 2, 3, 4, 5, 6, 7, 8};
    std::uint64_t best_cost = (std::numeric_limits<std::uint64_t>::max)();
    std::uint32_t best_u2c = 0;
    std::uint32_t best_cblock = 0;
    bool found_candidate = false;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> tried;

    for (const int extra : extras) {
        const auto fidx_end = checked_add(
            file_index_start_,
            static_cast<std::uint64_t>(file_count_ + extra) * 6,
            "file-index end");
        for (int mode = 0; mode < 3; ++mode) {
            const auto u2c_start =
                mode == 2 ? align_up(fidx_end, 16) : fidx_end;
            auto cblock_start = checked_add(
                u2c_start, u2c_entries * 10, "CBlock table offset");
            if (mode != 0) cblock_start = align_up(cblock_start, 8);
            const auto cblock_bytes =
                static_cast<std::uint64_t>(compressed_block_count_) * 9;
            if (!range_fits(cblock_start, cblock_bytes, layout_.size()) ||
                u2c_start > (std::numeric_limits<std::uint32_t>::max)() ||
                cblock_start > (std::numeric_limits<std::uint32_t>::max)()) {
                continue;
            }

            const auto candidate = std::pair{
                static_cast<std::uint32_t>(u2c_start),
                static_cast<std::uint32_t>(cblock_start)};
            if (std::find(tried.begin(), tried.end(), candidate) != tried.end()) {
                continue;
            }
            tried.push_back(candidate);
            u2c_start_ = candidate.first;
            cblock_start_ = candidate.second;

            // Match the upstream NAPS table-selection strategy: a valid
            // CBlock run map is mandatory, while U2C monotonicity contributes
            // to candidate preference rather than acting as an absolute gate.
            // Some valid layouts have non-canonical/unused U2C deltas in their
            // final group; actual U2C reads remain range-checked individually.
            bool monotone = true;
            if (!cblocks_consistent(monotone)) continue;

            const std::uint64_t cost =
                (monotone ? 0u : 2u) + (u2c_consistent() ? 0u : 1u);
            if (cost < best_cost) {
                best_cost = cost;
                best_u2c = candidate.first;
                best_cblock = candidate.second;
                found_candidate = true;
            }
            if (best_cost == 0) break;
        }
        if (best_cost == 0) break;
    }

    if (!found_candidate) {
        naps_error("no U2C/CBlock placement passed bounds and run-base validation.");
    }
    u2c_start_ = best_u2c;
    cblock_start_ = best_cblock;
}

bool NapsLayoutReader::u2c_consistent() const {
    const auto entries =
        (static_cast<std::uint64_t>(logical_block_count_) + 8) >> 3;
    std::uint64_t previous_base = 0;
    for (std::uint64_t index = 0; index < entries; ++index) {
        const auto position =
            static_cast<std::uint64_t>(u2c_start_) + index * 10;
        if (!range_fits(position, 10, layout_.size())) return false;
        const auto* entry = layout_.data() + position;
        const auto base =
            static_cast<std::uint32_t>(entry[0]) |
            (static_cast<std::uint32_t>(entry[1]) << 8) |
            (static_cast<std::uint32_t>(entry[2]) << 16);
        if (base < previous_base || base >= compressed_block_count_) {
            return false;
        }
        const auto first_block = index * 8;
        const auto valid_blocks = std::min<std::uint64_t>(
            8, static_cast<std::uint64_t>(logical_block_count_) - first_block);
        std::uint8_t previous_delta = 0;
        for (std::uint64_t within = 1; within < valid_blocks; ++within) {
            const auto value = entry[2 + within];
            const auto mapped = static_cast<std::uint64_t>(base) + value;
            if (value < previous_delta ||
                mapped >= compressed_block_count_) {
                return false;
            }
            previous_delta = value;
        }
        previous_base = base;
    }
    return true;
}

bool NapsLayoutReader::cblocks_consistent(bool& monotone) const {
    monotone = true;
    std::uint64_t previous_run_start = 0;
    for (std::uint32_t index = 0;
         index < compressed_block_count_;
         ++index) {
        const auto record = cblock(index);
        if (!record.run()) continue;
        if (index + 1 >= compressed_block_count_ ||
            cblock(index + 1).run()) {
            return false;
        }
        const auto start = checked_add(
            (record.run_start() / 2) * kNapsBlockSize,
            cblock(index + 1).c_offset(),
            "NAPS run base");
        if (start >= inner_image_->size()) return false;
        if (record.run_start() < previous_run_start) monotone = false;
        previous_run_start = record.run_start();
    }
    return true;
}

std::uint64_t NapsLayoutReader::disk_offset(
    const std::uint32_t index) const {
    if (index >= compressed_block_count_) {
        naps_error("DiskOffset CBlock index is outside the table.");
    }

    std::int64_t run_index = static_cast<std::int64_t>(index);
    while (run_index >= 0 &&
           !cblock(static_cast<std::uint32_t>(run_index)).run()) {
        --run_index;
    }
    if (run_index < 0 ||
        static_cast<std::uint64_t>(run_index) + 1 >= compressed_block_count_) {
        naps_error("CBlock has no preceding run-base record.");
    }

    const auto run = cblock(static_cast<std::uint32_t>(run_index));
    const auto first = cblock(static_cast<std::uint32_t>(run_index + 1));
    if (first.run()) {
        naps_error("run-base record is not followed by a data record.");
    }

    std::uint64_t relative = 0;
    for (std::uint32_t current = static_cast<std::uint32_t>(run_index + 1);
         current < index;
         ++current) {
        const auto current_record = cblock(current);
        const auto next_record = cblock(current + 1);
        auto advance =
            (next_record.c_offset() - current_record.c_offset()) & 0x3ffff;
        if (advance == 0) advance = static_cast<std::uint32_t>(kNapsBlockSize);
        relative = checked_add(relative, advance, "NAPS run-relative offset");
    }

    std::uint64_t offset = 0;
    switch (base_mode_.load(std::memory_order_acquire)) {
    case 1:
        offset = checked_add(
            checked_add(run.tweak() << 15, first.c_offset() & 0xffff,
                        "NAPS tweak address"),
            relative, "NAPS disk offset");
        break;
    case 2:
        offset = checked_add(
            checked_add(run.high_base(), run.c_offset() & 0x3ffff,
                        "NAPS high-base address"),
            relative, "NAPS disk offset");
        break;
    case 3:
        offset = checked_add(
            checked_add(run.tweak_wide() << 15, first.c_offset() & 0xffff,
                        "NAPS wide-tweak address"),
            relative, "NAPS disk offset");
        break;
    case 4:
        offset = checked_add(
            checked_add(run.tweak_extended19() << 15,
                        first.c_offset() & 0xffff,
                        "NAPS extended-tweak address"),
            relative, "NAPS disk offset");
        break;
    default:
        offset = checked_add(
            checked_add((run.run_start() / 2) * kNapsBlockSize,
                        first.c_offset(), "NAPS run-base address"),
            relative, "NAPS disk offset");
        break;
    }
    if (offset > inner_image_->size()) {
        naps_error("CBlock disk offset lies outside the nested image.");
    }
    return offset;
}

std::uint32_t NapsLayoutReader::find_first_file_block(
    const std::uint64_t file_offset) const {
    if (file_offset >= logical_size_ ||
        file_offset > (std::numeric_limits<std::uint64_t>::max)() / 2) {
        naps_error("file logical offset is outside the NAPS image.");
    }
    const auto logical_block = static_cast<std::uint32_t>(
        file_offset / kNapsBlockSize);
    const auto first = u2c(logical_block);
    const auto selector = static_cast<std::uint32_t>(
        (file_offset * 2) & 0x7ffff);
    const auto end = std::min<std::uint64_t>(
        compressed_block_count_,
        static_cast<std::uint64_t>(first) + 4096);
    for (std::uint64_t index = first; index < end && index + 1 < compressed_block_count_; ++index) {
        const auto record = cblock(static_cast<std::uint32_t>(index));
        if (!record.run() && record.u_offset() == selector) {
            return static_cast<std::uint32_t>(index);
        }
    }
    naps_error("no CBlock record matches the NAPS per-file UOffset selector.");
}

std::vector<std::uint8_t> NapsLayoutReader::decode_cblock(
    const std::uint32_t index,
    const std::uint32_t logical_length) const {
    if (index >= compressed_block_count_ ||
        index + 1 >= compressed_block_count_ ||
        logical_length == 0 ||
        logical_length > kNapsBlockSize) {
        naps_error("CBlock index or logical block length is invalid.");
    }

    const auto record = cblock(index);
    // Metadata U2C entries may point at Run records. Application-file callers
    // pass only data records from data_cblock_indices_.
    const auto next = cblock(index + 1);
    const auto stored_span =
        (next.c_offset() - record.c_offset()) & 0x3ffff;
    const auto source_offset = disk_offset(index);

    std::vector<std::uint8_t> output(logical_length);
    const bool full_verbatim =
        stored_span == 0 && logical_length == kNapsBlockSize;
    if (stored_span >= logical_length || full_verbatim) {
        if (!range_fits(source_offset, logical_length, inner_image_->size())) {
            naps_error("verbatim CBlock exceeds the nested image.");
        }
        read_exact(*inner_image_, source_offset, output);
        return output;
    }

    if (!decoder_) {
        throw PackageFilesystemError(
            "NAPS CBlock is Kraken-compressed or partial-verbatim; supply a verified decoder provider.");
    }
    if (!record.codec_selectors_supported(logical_length)) {
        naps_error("compressed CBlock uses an unsupported Even/Odd codec selector.");
    }
    if (record.kde_predictor() != 0 || record.shuffle_index() != 0) {
        naps_error("compressed CBlock uses an unsupported KDE predictor or shuffle selector.");
    }
    const auto encoded_length = stored_span == 0
        ? static_cast<std::uint32_t>(kNapsBlockSize)
        : stored_span;
    if (encoded_length > kNapsBlockSize ||
        !range_fits(source_offset, encoded_length, inner_image_->size())) {
        naps_error("compressed CBlock source range is invalid.");
    }
    std::vector<std::uint8_t> encoded(encoded_length);
    read_exact(*inner_image_, source_offset, encoded);
    const auto even_length = record.even_length();
    if (even_length > encoded.size()) {
        naps_error("NAPS EvenLength exceeds the stored CBlock payload.");
    }
    if (!decoder_->decode_kraken_block(
            encoded, record.predictor_flags(logical_length), even_length, output)) {
        naps_error("verified Kraken decoder rejected a compressed CBlock.");
    }
    return output;
}

std::shared_ptr<const std::vector<std::uint8_t>>
NapsLayoutReader::logical_block(const std::uint32_t block) const {
    {
        std::lock_guard lock(cache_mutex_);
        const auto found = cache_.find(block);
        if (found != cache_.end()) {
            const auto position = std::find(
                cache_order_.begin(), cache_order_.end(), block);
            if (position != cache_order_.end()) cache_order_.erase(position);
            cache_order_.push_back(block);
            return found->second;
        }

        const auto cblock_index = u2c(block);
        auto output = std::make_shared<std::vector<std::uint8_t>>(
            decode_cblock(cblock_index,
                            static_cast<std::uint32_t>(kNapsBlockSize)));

        std::shared_ptr<const std::vector<std::uint8_t>> immutable = output;
        cache_.emplace(block, immutable);
        cache_order_.push_back(block);
        if (cache_order_.size() > kCacheBlocks) {
            const auto expired = cache_order_.front();
            cache_order_.pop_front();
            cache_.erase(expired);
        }
        return immutable;
    }
}

bool NapsLayoutReader::can_read_file_without_decoder(
    const std::uint64_t file_logical_offset,
    const std::uint64_t file_size) const {
    if (!range_fits(file_logical_offset, file_size, logical_size_)) {
        return false;
    }
    if (file_size == 0 || decoder_) {
        return true;
    }

    const auto first_file_cblock = find_first_file_block(file_logical_offset);
    const auto first_data = std::lower_bound(
        data_cblock_indices_.begin(),
        data_cblock_indices_.end(),
        first_file_cblock);
    if (first_data == data_cblock_indices_.end() ||
        *first_data != first_file_cblock) {
        return false;
    }

    const auto first_ordinal = static_cast<std::uint64_t>(
        std::distance(data_cblock_indices_.begin(), first_data));
    constexpr auto block_size = kNapsBlockSize;
    const auto block_count = file_size / block_size +
        (file_size % block_size == 0 ? 0 : 1);
    if (first_ordinal > data_cblock_indices_.size() ||
        block_count > data_cblock_indices_.size() - first_ordinal) {
        return false;
    }

    std::uint64_t consumed = 0;
    for (std::uint64_t block = 0; block < block_count; ++block) {
        const auto data_index = first_ordinal + block;
        const auto cblock_index =
            data_cblock_indices_[static_cast<std::size_t>(data_index)];
        if (cblock_index + 1 >= compressed_block_count_) {
            return false;
        }

        const auto record = cblock(cblock_index);
        const auto next = cblock(cblock_index + 1);
        const auto stored_span =
            (next.c_offset() - record.c_offset()) & 0x3ffff;
        const auto logical_length = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(block_size, file_size - consumed));
        const bool full_verbatim =
            stored_span == 0 && logical_length == block_size;
        if (stored_span < logical_length && !full_verbatim) {
            return false;
        }

        const auto source_offset = disk_offset(cblock_index);
        if (!range_fits(source_offset, logical_length, inner_image_->size())) {
            return false;
        }
        consumed += logical_length;
    }

    return consumed == file_size;
}

std::size_t NapsLayoutReader::read_file_at(
    const std::uint64_t file_logical_offset,
    const std::uint64_t file_size,
    const std::uint64_t file_offset,
    const std::span<std::uint8_t> destination) const {
    if (destination.empty() || file_offset >= file_size) return 0;
    if (!range_fits(file_logical_offset, file_size, logical_size_)) {
        naps_error("application file logical range exceeds the NAPS image.");
    }

    const auto wanted = static_cast<std::size_t>(
        std::min<std::uint64_t>(file_size - file_offset, destination.size()));
    if (wanted == 0) return 0;
    const auto request_end = checked_add(
        file_offset, wanted, "application file read range");

    // UOffset identifies the first CBlock of the file only. Later blocks
    // follow sequentially in the data-CBlock stream, with Run markers
    // removed by the compact ordinal index built at mount time.
    const auto first_file_cblock = find_first_file_block(file_logical_offset);
    const auto first_data = std::lower_bound(
        data_cblock_indices_.begin(),
        data_cblock_indices_.end(),
        first_file_cblock);
    if (first_data == data_cblock_indices_.end() ||
        *first_data != first_file_cblock) {
        naps_error("UOffset did not resolve to an indexed data CBlock.");
    }

    const auto first_file_data_ordinal = static_cast<std::uint64_t>(
        std::distance(data_cblock_indices_.begin(), first_data));
    const auto first_requested_block = file_offset / kNapsBlockSize;
    const auto first_requested_ordinal = checked_add(
        first_file_data_ordinal,
        first_requested_block,
        "application data-CBlock ordinal");
    if (first_requested_ordinal >= data_cblock_indices_.size()) {
        naps_error("application file seek exceeds the indexed data-CBlock stream.");
    }

    std::uint64_t consumed = first_requested_block * kNapsBlockSize;
    std::uint64_t data_ordinal = first_requested_ordinal;
    std::size_t copied = 0;
    while (consumed < request_end) {
        if (data_ordinal >= data_cblock_indices_.size()) {
            naps_error("application file CBlock sequence ended before the requested range.");
        }
        const auto cblock_index =
            data_cblock_indices_[static_cast<std::size_t>(data_ordinal)];
        const auto logical_length = static_cast<std::uint32_t>(
            std::min<std::uint64_t>(
                kNapsBlockSize, file_size - consumed));
        const auto block = decode_cblock(cblock_index, logical_length);
        const auto block_end = checked_add(
            consumed, logical_length, "application file block boundary");

        const auto overlap_start = std::max(consumed, file_offset);
        const auto overlap_end = std::min(block_end, request_end);
        if (overlap_end > overlap_start) {
            const auto source_offset = static_cast<std::size_t>(
                overlap_start - consumed);
            const auto target_offset = static_cast<std::size_t>(
                overlap_start - file_offset);
            const auto amount = static_cast<std::size_t>(
                overlap_end - overlap_start);
            std::copy_n(
                block.data() + source_offset,
                amount,
                destination.data() + target_offset);
            copied += amount;
        }

        consumed = block_end;
        ++data_ordinal;
    }

    if (copied != wanted) {
        naps_error("NAPS application file read did not cover the requested range.");
    }
    return copied;
}

std::size_t NapsLayoutReader::read_logical_at(
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) const {
    if (destination.empty() || offset >= logical_size_) return 0;
    const auto available = logical_size_ - offset;
    const auto wanted = static_cast<std::size_t>(
        std::min<std::uint64_t>(available, destination.size()));

    std::size_t completed = 0;
    auto logical_offset = offset;
    while (completed < wanted) {
        const auto block_index =
            static_cast<std::uint32_t>(logical_offset / kNapsBlockSize);
        const auto block_offset =
            static_cast<std::size_t>(logical_offset % kNapsBlockSize);
        const auto count = std::min<std::size_t>(
            wanted - completed,
            static_cast<std::size_t>(kNapsBlockSize) - block_offset);
        const auto block = logical_block(block_index);
        std::copy_n(
            block->data() + block_offset,
            count,
            destination.data() + completed);
        completed += count;
        logical_offset += count;
    }
    return completed;
}

std::uint64_t NapsLayoutReader::probe_inner_pfs_superblock() const {
    std::vector<std::uint64_t> candidates;
    for (const auto boundary : boundaries_) {
        if (boundary < logical_size_ &&
            (boundary & (kNapsBlockSize - 1)) == 0) {
            candidates.push_back(boundary);
        }
    }
    std::sort(candidates.begin(), candidates.end(), std::greater<>());
    candidates.erase(
        std::unique(candidates.begin(), candidates.end()),
        candidates.end());
    if (candidates.size() > 512) candidates.resize(512);

    std::exception_ptr first_failure;
    std::array<std::uint8_t, 0x100> superblock{};
    for (const auto candidate : candidates) {
        for (int mode = 0; mode < 5; ++mode) {
            {
                std::lock_guard lock(cache_mutex_);
                base_mode_.store(mode, std::memory_order_release);
                cache_.clear();
                cache_order_.clear();
            }
            try {
                if (read_logical_at(candidate, superblock) != superblock.size()) {
                    continue;
                }
                if (u64_le(superblock.data()) == 2 &&
                    u64_le(superblock.data() + 8) == 20130315) {
                    return candidate;
                }
            } catch (const PackageFilesystemError&) {
                if (!first_failure) first_failure = std::current_exception();
            }
        }
    }
    if (first_failure) std::rethrow_exception(first_failure);
    naps_error("none of the highest 512 aligned file boundaries decoded as the inner PFS v2 superblock.");
}

std::shared_ptr<const IReadOnlyByteSource>
NapsLayoutReader::open_inner_metadata_view() const {
    const auto base = probe_inner_pfs_superblock();
    return std::make_shared<NapsMetadataByteSource>(
        shared_from_this(), base, logical_size_ - base);
}

std::uint64_t NapsLayoutReader::logical_size() const noexcept {
    return logical_size_;
}

std::uint64_t NapsLayoutReader::inner_image_size() const noexcept {
    return inner_image_->size();
}

std::uint32_t NapsLayoutReader::logical_block_count() const noexcept {
    return logical_block_count_;
}

} // namespace abrj
