#include "abrj/byte_source.hpp"

#include <algorithm>
#include <fstream>
#include <limits>
#include <mutex>
#include <system_error>
#include <utility>

#include <filesystem>
#include <span>
namespace abrj {

struct ReadOnlyFileByteSource::Impl {
    explicit Impl(const std::filesystem::path& file_path)
        : file_path(file_path), stream(file_path, std::ios::binary) {
        if (!stream.is_open()) {
            throw ByteSourceError("Could not open package source for read-only access: " +
                                  file_path.string());
        }

        std::error_code error;
        const auto status = std::filesystem::status(file_path, error);
        if (error || !std::filesystem::is_regular_file(status)) {
            throw ByteSourceError("Package source must be an existing regular file: " +
                                  file_path.string());
        }

        const auto file_size = std::filesystem::file_size(file_path, error);
        if (error) {
            throw ByteSourceError("Could not determine package source size: " +
                                  file_path.string());
        }
        if (file_size > static_cast<std::uintmax_t>(
                (std::numeric_limits<std::uint64_t>::max)()) ||
            file_size > static_cast<std::uintmax_t>(
                (std::numeric_limits<std::streamoff>::max)())) {
            throw ByteSourceError("Package source exceeds the supported file-offset range.");
        }
        captured_size = static_cast<std::uint64_t>(file_size);
    }

    std::filesystem::path file_path;
    mutable std::ifstream stream;
    mutable std::mutex mutex;
    std::uint64_t captured_size{0};
};

ReadOnlyFileByteSource::ReadOnlyFileByteSource(
    const std::filesystem::path& path)
    : impl_(std::make_unique<Impl>(path)) {}

ReadOnlyFileByteSource::~ReadOnlyFileByteSource() = default;

ReadOnlyFileByteSource::ReadOnlyFileByteSource(
    ReadOnlyFileByteSource&&) noexcept = default;

ReadOnlyFileByteSource& ReadOnlyFileByteSource::operator=(
    ReadOnlyFileByteSource&&) noexcept = default;

std::uint64_t ReadOnlyFileByteSource::size() const noexcept {
    return impl_ ? impl_->captured_size : 0;
}

std::size_t ReadOnlyFileByteSource::read_at(
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) const {
    if (!impl_) throw ByteSourceError("Package source is not open.");
    if (destination.empty() || offset >= impl_->captured_size) return 0;

    const auto available = impl_->captured_size - offset;
    const auto stream_limit = static_cast<std::uint64_t>(
        (std::numeric_limits<std::streamsize>::max)());
    const auto requested_u64 = std::min<std::uint64_t>(
        {available, static_cast<std::uint64_t>(destination.size()), stream_limit});
    if (requested_u64 == 0) return 0;

    if (offset > static_cast<std::uint64_t>(
            (std::numeric_limits<std::streamoff>::max)())) {
        throw ByteSourceError("Package read offset exceeds the supported file-offset range.");
    }

    std::lock_guard lock(impl_->mutex);
    impl_->stream.clear();
    impl_->stream.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!impl_->stream) {
        throw ByteSourceError("Could not seek within the original package file.");
    }

    const auto requested = static_cast<std::streamsize>(requested_u64);
    impl_->stream.read(reinterpret_cast<char*>(destination.data()), requested);
    const auto obtained = impl_->stream.gcount();
    if (obtained < 0) {
        throw ByteSourceError("Package file returned a negative read count.");
    }
    if (impl_->stream.bad()) {
        throw ByteSourceError("I/O error while reading the original package file.");
    }
    return static_cast<std::size_t>(obtained);
}

const std::filesystem::path& ReadOnlyFileByteSource::path() const noexcept {
    static const std::filesystem::path empty_path;
    return impl_ ? impl_->file_path : empty_path;
}

ByteSourceSlice::ByteSourceSlice(
    std::shared_ptr<const IReadOnlyByteSource> source,
    const std::uint64_t base_offset,
    const std::uint64_t length)
    : source_(std::move(source)),
      base_offset_(base_offset),
      length_(length) {
    if (!source_) {
        throw std::invalid_argument("Byte source slice requires an underlying source.");
    }
    const auto source_size = source_->size();
    if (base_offset_ > source_size || length_ > source_size - base_offset_) {
        throw std::out_of_range("Byte source slice exceeds the underlying source.");
    }
}

std::uint64_t ByteSourceSlice::size() const noexcept {
    return length_;
}

std::size_t ByteSourceSlice::read_at(
    const std::uint64_t offset,
    const std::span<std::uint8_t> destination) const {
    if (destination.empty() || offset >= length_) return 0;
    const auto available = length_ - offset;
    const auto requested = static_cast<std::size_t>(
        std::min<std::uint64_t>(available, destination.size()));
    const auto absolute_offset = base_offset_ + offset;
    const auto obtained = source_->read_at(
        absolute_offset, destination.first(requested));
    if (obtained > requested) {
        throw ByteSourceError("Underlying byte source returned more bytes than requested.");
    }
    return obtained;
}

std::uint64_t ByteSourceSlice::base_offset() const noexcept {
    return base_offset_;
}

} // namespace abrj
