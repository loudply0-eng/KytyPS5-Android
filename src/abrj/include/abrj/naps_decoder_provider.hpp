#pragma once

#include "abrj/naps_layout_reader.hpp"

#include <memory>

namespace abrj {

// Returns an optional, platform-provided NAPS block decoder. On Android this
// loads the separately packaged NativeAOT Kraken decoder. Other platforms
// deliberately return null and retain the existing fail-closed behavior.
[[nodiscard]] std::shared_ptr<const INapsBlockDecoder>
make_platform_naps_block_decoder();

} // namespace abrj
