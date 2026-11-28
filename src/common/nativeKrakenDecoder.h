#pragma once

#include "abrj/naps_layout_reader.hpp"

#include <memory>

namespace Common {

// Loads the optional Windows x64 NativeAOT Kraken decoder placed beside the
// current executable. Returns null on other platforms or when the plugin is
// unavailable/incompatible; unsupported blocks remain fail-closed.
[[nodiscard]] std::shared_ptr<const abrj::INapsBlockDecoder>
CreateNativeKrakenDecoder();

} // namespace Common
