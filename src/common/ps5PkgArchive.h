#ifndef KYTY_COMMON_PS5_PKG_ARCHIVE_H_
#define KYTY_COMMON_PS5_PKG_ARCHIVE_H_

#include "common/archiveReader.h"

#include <filesystem>
#include <memory>

namespace Common {

// Opens a supported, readable PS5 FIH/NAPS package as an immutable virtual
// application archive. Unsupported encryption or compressed NAPS blocks are
// rejected; the original package is never extracted or rewritten.
[[nodiscard]] std::shared_ptr<ArchiveReader> OpenPs5PkgArchive(
    const std::filesystem::path& path);

} // namespace Common

#endif /* KYTY_COMMON_PS5_PKG_ARCHIVE_H_ */
