#include "common/nativeKrakenDecoder.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <filesystem>
#include <vector>
#endif

namespace Common {
namespace {

#if defined(_WIN32)
constexpr int kExpectedDecoderAbi = 1;

using AbiVersionFunction = int(__cdecl*)();
using DecodeBlockFunction = int(__cdecl*)(
    const std::uint8_t* source,
    std::int32_t source_length,
    std::int32_t codec_flags,
    std::int32_t even_compressed_length,
    std::uint8_t* destination,
    std::int32_t destination_length);

class NativeAotKrakenDecoder final : public abrj::INapsBlockDecoder {
public:
    NativeAotKrakenDecoder(HMODULE module, DecodeBlockFunction decode)
        : module_(module), decode_(decode) {}

    ~NativeAotKrakenDecoder() override {
        if (module_ != nullptr) FreeLibrary(module_);
    }

    bool decode_kraken_block(
        const std::span<const std::uint8_t> encoded,
        const std::uint8_t codec_flags,
        const std::uint32_t even_length,
        const std::span<std::uint8_t> decoded_output) const override {
        constexpr auto maximum = static_cast<std::size_t>(0x40000);
        if (decode_ == nullptr || encoded.empty() ||
            encoded.size() > maximum || decoded_output.empty() ||
            decoded_output.size() > maximum ||
            even_length > encoded.size() ||
            encoded.size() > static_cast<std::size_t>(
                (std::numeric_limits<std::int32_t>::max)()) ||
            decoded_output.size() > static_cast<std::size_t>(
                (std::numeric_limits<std::int32_t>::max)())) {
            return false;
        }
        const auto result = decode_(
            encoded.data(),
            static_cast<std::int32_t>(encoded.size()),
            static_cast<std::int32_t>(codec_flags),
            static_cast<std::int32_t>(even_length),
            decoded_output.data(),
            static_cast<std::int32_t>(decoded_output.size()));
        return result == 0;
    }

private:
    HMODULE module_{nullptr};
    DecodeBlockFunction decode_{nullptr};
};

std::shared_ptr<const abrj::INapsBlockDecoder> LoadNativeAotDecoder() {
    std::vector<wchar_t> executable_path(32768, L'\\0');
    const auto length = GetModuleFileNameW(
        nullptr,
        executable_path.data(),
        static_cast<DWORD>(executable_path.size()));
    if (length == 0 || length >= static_cast<DWORD>(executable_path.size())) return {};

    const std::filesystem::path executable(
        std::wstring(executable_path.data(), length));
    const auto plugin_path =
        executable.parent_path() / L"KytyKrakenDecoder.dll";
    const auto module = LoadLibraryExW(
        plugin_path.c_str(),
        nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (module == nullptr) return {};

    const auto version = reinterpret_cast<AbiVersionFunction>(
        GetProcAddress(module, "kyty_kraken_abi_version"));
    const auto decode = reinterpret_cast<DecodeBlockFunction>(
        GetProcAddress(module, "kyty_kraken_decode_block"));
    if (version == nullptr || decode == nullptr ||
        version() != kExpectedDecoderAbi) {
        FreeLibrary(module);
        return {};
    }

    return std::make_shared<NativeAotKrakenDecoder>(module, decode);
}
#endif

} // namespace

std::shared_ptr<const abrj::INapsBlockDecoder>
CreateNativeKrakenDecoder() {
#if defined(_WIN32)
    static std::once_flag once;
    static std::shared_ptr<const abrj::INapsBlockDecoder> decoder;
    std::call_once(once, [] { decoder = LoadNativeAotDecoder(); });
    return decoder;
#else
    return {};
#endif
}

} // namespace Common
