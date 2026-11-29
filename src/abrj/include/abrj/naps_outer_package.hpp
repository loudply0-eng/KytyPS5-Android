#pragma once

#include "abrj/fih_package.hpp"

#include <memory>

namespace abrj {

// Read-only views discovered through the special PS5/NAPS outer inode table.
// inner_image is a bounded view of pfs_image.dat from its required block-zero
// start; naps_layout is a bounded view of naps_pkg_layout.dat. Both are backed
// by the original FIH/PKG file.
struct NapsOuterPackageView {
    FihPackageView container;
    std::shared_ptr<const IReadOnlyByteSource> inner_image;
    std::shared_ptr<const IReadOnlyByteSource> naps_layout;
    std::uint64_t inner_image_size{0};
};

// Parses the special signed 32-bit NAPS outer inode layout (0x2C8-byte records)
// used by the FIH/NAPS pipeline. This is deliberately separate from the
// generic PfsFilesystem inode parser. Encrypted outer PFS is rejected unless a
// legitimate decryption provider is added in a later change.
[[nodiscard]] NapsOuterPackageView open_naps_outer_package(
    std::shared_ptr<const IReadOnlyByteSource> package);

} // namespace abrj
