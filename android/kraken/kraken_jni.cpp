#include <jni.h>

#include <cstdint>
#include <limits>
#include <mutex>
#include <vector>

#include <dlfcn.h>

namespace {

using ApiVersion = int (*)();
using DecodeBlock = int (*)(
    const std::uint8_t*,
    std::int32_t,
    std::int32_t,
    std::int32_t,
    std::uint8_t*,
    std::int32_t);

struct DecoderApi {
    void* handle{nullptr};
    ApiVersion api_version{nullptr};
    DecodeBlock decode{nullptr};
};

DecoderApi& decoder_api() {
    static DecoderApi api = [] {
        DecoderApi result;
        result.handle = dlopen("libkyty_kraken.so", RTLD_NOW | RTLD_LOCAL);
        if (result.handle == nullptr) return result;
        result.api_version = reinterpret_cast<ApiVersion>(
            dlsym(result.handle, "kyty_kraken_api_version"));
        result.decode = reinterpret_cast<DecodeBlock>(
            dlsym(result.handle, "kyty_kraken_decode_block"));
        if (result.api_version == nullptr || result.decode == nullptr ||
            result.api_version() != 1) {
            dlclose(result.handle);
            return DecoderApi{};
        }
        return result;
    }();
    return api;
}

} // namespace

extern "C" JNIEXPORT jint JNICALL
Java_com_kytyps5_android_library_KrakenNative_nativeApiVersion(
    JNIEnv*, jobject) {
    auto& api = decoder_api();
    return api.decode != nullptr ? api.api_version() : 0;
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_kytyps5_android_library_KrakenNative_nativeDecodeBlock(
    JNIEnv* env,
    jobject,
    jbyteArray payload,
    jint flags,
    jint first_chunk_compressed_length,
    jint output_length) {
    if (env == nullptr || payload == nullptr ||
        output_length <= 0 || output_length > 0x40000) {
        return nullptr;
    }
    const auto payload_length = env->GetArrayLength(payload);
    if (payload_length <= 0 || payload_length > 0x40000) return nullptr;

    auto& api = decoder_api();
    if (api.decode == nullptr) return nullptr;

    jbyte* payload_bytes = env->GetByteArrayElements(payload, nullptr);
    if (payload_bytes == nullptr) return nullptr;

    std::vector<std::uint8_t> output(
        static_cast<std::size_t>(output_length));
    const int status = api.decode(
        reinterpret_cast<const std::uint8_t*>(payload_bytes),
        static_cast<std::int32_t>(payload_length),
        static_cast<std::int32_t>(flags),
        static_cast<std::int32_t>(first_chunk_compressed_length),
        output.data(),
        static_cast<std::int32_t>(output.size()));
    env->ReleaseByteArrayElements(payload, payload_bytes, JNI_ABORT);

    if (status != 0) return nullptr;
    jbyteArray result = env->NewByteArray(output_length);
    if (result == nullptr) return nullptr;
    env->SetByteArrayRegion(
        result, 0, output_length,
        reinterpret_cast<const jbyte*>(output.data()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }
    return result;
}
