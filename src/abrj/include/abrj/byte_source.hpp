#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>

namespace abrj {

class ByteSourceError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Read-only positional byte source. Implementations must support concurrent
// read_at calls and must never mutate the underlying bytes.
class IReadOnlyByteSource {
public:
    virtual ~IReadOnlyByteSource() = default;

    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;

    // Returns up to destination.size() bytes beginning at offset. Returns
    // zero at/after EOF and may return a short positive read.
    [[nodiscard]] virtual std::size_t read_at(
        std::uint64_t offset,
        std::span<std::uint8_t> destination) const = 0;
};

// Opens an existing regular file read-only. The file is not copied or mapped
// into memory. The size is captured at open time; truncation is surfaced as a
// short read and growth beyond the captured size is ignored.
class ReadOnlyFileByteSource final : public IReadOnlyByteSource {
public:
    explicit ReadOnlyFileByteSource(const std::filesystem::path& path);
    ~ReadOnlyFileByteSource() override;

    ReadOnlyFileByteSource(const ReadOnlyFileByteSource&) = delete;
    ReadOnlyFileByteSource& operator=(const ReadOnlyFileByteSource&) = delete;
    ReadOnlyFileByteSource(ReadOnlyFileByteSource&&) noexcept;
    ReadOnlyFileByteSource& operator=(ReadOnlyFileByteSource&&) noexcept;

    [[nodiscard]] std::uint64_t size() const noexcept override;
    [[nodiscard]] std::size_t read_at(
        std::uint64_t offset,
        std::span<std::uint8_t> destination) const override;

    [[nodiscard]] const std::filesystem::path& path() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// A non-owning logical subrange that retains the underlying source. All reads
// are translated to absolute offsets in the original source. Nested views do
// not allocate or copy source data.
class ByteSourceSlice final : public IReadOnlyByteSource {
public:
    ByteSourceSlice(
        std::shared_ptr<const IReadOnlyByteSource> source,
        std::uint64_t base_offset,
        std::uint64_t length);

    [[nodiscard]] std::uint64_t size() const noexcept override;
    [[nodiscard]] std::size_t read_at(
        std::uint64_t offset,
        std::span<std::uint8_t> destination) const override;

    [[nodiscard]] std::uint64_t base_offset() const noexcept;

private:
    std::shared_ptr<const IReadOnlyByteSource> source_;
    std::uint64_t base_offset_{0};
    std::uint64_t length_{0};
};

} // namespace abrj
