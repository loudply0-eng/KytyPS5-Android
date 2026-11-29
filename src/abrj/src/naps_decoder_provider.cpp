#include "abrj/naps_decoder_provider.hpp"

#include <cstdint>
#include <limits>
#include <memory>

#if defined(__ANDROID__)
#include <dlfcn.h>
#endif

namespace abrj {
namespace {

#if defined(__ANDROID__)
class AndroidNativeAotNapsBlockDecoder final : public INapsBlockDecoder {
public:
    using ApiVersion = int (*)();
    using DecodeBlock = int (*)(
        const std::uint8_t*,
        std::int32_t,
        std::int32_t,
        std::int32_t,
        std::uint8_t*,
        std::int32_t);

    AndroidNativeAotNapsBlockDecoder() {
        handle_ = dlopen("libkyty_kraken.so", RTLD_NOW | RTLD_LOCAL);
        if (handle_ == nullptr) return;

        api_version_ = reinterpret_cast<ApiVersion>(
            dlsym(handle_, "kyty_kraken_api_version"));
        decode_ = reinterpret_cast<DecodeBlock>(
            dlsym(handle_, "kyty_kraken_decode_block"));
        if (api_version_ == nullptr || decode_ == nullptr ||
            api_version_() != 1) {
            dlclose(handle_);
            handle_ = nullptr;
            api_version_ = nullptr;
            decode_ = nullptr;
        }
    }

    ~AndroidNativeAotNapsBlockDecoder() override {
        if (handle_ != nullptr) dlclose(handle_);
    }

    [[nodiscard]] bool available() const noexcept {
        return handle_ != nullptr && decode_ != nullptr;
    }

    [[nodiscard]] bool decode_kraken_block(
        const std::span<const std::uint8_t> encoded,
        const std::uint8_t predictor_flags,
        const std::uint32_t even_length,
        const std::span<std::uint8_t> decoded_output) const override {
        if (!available() || encoded.empty() || decoded_output.empty() ||
            encoded.size() > 0x40000 || decoded_output.size() > 0x40000 ||
            encoded.size() > static_cast<std::size_t>(
                (std::numeric_limits<std::int32_t>::max)()) ||
            decoded_output.size() > static_cast<std::size_t>(
                (std::numeric_limits<std::int32_t>::max)()) ||
            even_length > static_cast<std::uint32_t>(
                (std::numeric_limits<std::int32_t>::max)())) {
            return false;
        }

        return decode_(
            encoded.data(),
            static_cast<std::int32_t>(encoded.size()),
            static_cast<std::int32_t>(predictor_flags),
            static_cast<std::int32_t>(even_length),
            decoded_output.data(),
            static_cast<std::int32_t>(decoded_output.size())) == 0;
    }

private:
    void* handle_{nullptr};
    ApiVersion api_version_{nullptr};
    DecodeBlock decode_{nullptr};
};
#endif

} // namespace

std::shared_ptr<const INapsBlockDecoder> make_platform_naps_block_decoder() {
#if defined(__ANDROID__)
    auto decoder = std::make_shared<AndroidNativeAotNapsBlockDecoder>();
    if (decoder->available()) return decoder;
#endif
    return {};
}

} // namespace abrj
