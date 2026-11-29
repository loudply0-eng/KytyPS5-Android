#include "common/ps5PkgArchive.h"

#include "abrj/byte_source.hpp"
#include "abrj/naps_application_filesystem.hpp"
#include "abrj/naps_decoder_provider.hpp"
#include "abrj/package_filesystem.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Common {
namespace {

std::string FoldAscii(std::string_view value) {
    std::string folded(value);
    for (auto& character : folded) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte >= 'A' && byte <= 'Z') {
            character = static_cast<char>(byte + ('a' - 'A'));
        }
    }
    return folded;
}

bool IsPackageExtension(const std::filesystem::path& path) {
    auto extension = path.extension().string();
    extension = FoldAscii(extension);
    return extension == ".pkg" || extension == ".fpkg";
}

class Ps5PkgArchiveReader final : public ArchiveReader {
public:
    explicit Ps5PkgArchiveReader(
        std::shared_ptr<const abrj::IReadOnlyPackageFileSystem> filesystem)
        : m_filesystem(std::move(filesystem)) {
        if (!m_filesystem) {
            throw abrj::PackageFilesystemError(
                "PS5 package mount returned no application filesystem.");
        }

        const auto root = m_filesystem->stat("");
        if (!root || root->kind != abrj::PackageEntryKind::Directory) {
            throw abrj::PackageFilesystemError(
                "PS5 package does not expose a virtual application root.");
        }
        m_entries_by_path.emplace("", *root);

        std::vector<std::string> pending{""};
        for (std::size_t index = 0; index < pending.size(); ++index) {
            const auto& directory = pending[index];
            const auto children = m_filesystem->list(directory);
            for (const auto& child : children) {
                if (!abrj::is_safe_package_relative_path(child.path) ||
                    child.path.empty()) {
                    throw abrj::PackageFilesystemError(
                        "PS5 package returned an unsafe virtual path.");
                }
                if (!m_entries_by_path.emplace(
                        FoldAscii(child.path), child).second) {
                    throw abrj::PackageFilesystemError(
                        "PS5 package contains duplicate or case-colliding paths.");
                }
                if (!m_entries_by_id.emplace(child.id, child).second) {
                    throw abrj::PackageFilesystemError(
                        "PS5 package contains duplicate entry identifiers.");
                }
                if (child.kind == abrj::PackageEntryKind::Directory) {
                    if (pending.size() >= 250'001) {
                        throw abrj::PackageFilesystemError(
                            "PS5 package directory count exceeds the safety limit.");
                    }
                    pending.push_back(child.path);
                }
            }
        }

        const auto eboot = m_entries_by_path.find("eboot.bin");
        if (eboot == m_entries_by_path.end() ||
            eboot->second.kind != abrj::PackageEntryKind::File) {
            throw abrj::PackageFilesystemError(
                "PS5 package does not contain a root app0 eboot.bin.");
        }

        // Mounting the directory table is not enough to expose a runnable
        // library entry: prove the eboot's first bytes are actually readable
        // through the NAPS block map. This rejects packages whose executable
        // intersects unsupported compressed blocks when no verified decoder
        // has been supplied, rather than showing a false-positive Play path.
        constexpr std::array<std::uint8_t, 4> elf_magic{
            0x7f, 'E', 'L', 'F'
        };
        constexpr std::array<std::uint8_t, 4> self_magic{
            0x4f, 0x15, 0x3d, 0x1d
        };
        constexpr std::array<std::uint8_t, 4> kernel_self_magic{
            0x54, 0x14, 0xf5, 0xee
        };
        constexpr std::uint64_t maximum_eboot_bytes = 512ull * 1024 * 1024;
        if (eboot->second.size == 0 ||
            eboot->second.size > maximum_eboot_bytes) {
            throw abrj::PackageFilesystemError(
                "PS5 package eboot.bin is empty or exceeds the 512 MiB launch-input safety limit.");
        }

        std::array<std::uint8_t, 4> eboot_probe{};
        const auto probe_bytes = m_filesystem->read_at(
            eboot->second.id, 0, std::span<std::uint8_t>(eboot_probe));
        if (probe_bytes != eboot_probe.size()) {
            throw abrj::PackageFilesystemError(
                "PS5 package eboot.bin is not readable by the current NAPS decoder path.");
        }
        const bool is_elf = eboot_probe == elf_magic;
        const bool is_self = eboot_probe == self_magic ||
                             eboot_probe == kernel_self_magic;
        if (!is_elf && !is_self) {
            throw abrj::PackageFilesystemError(
                "PS5 package eboot.bin has neither an ELF nor a supported SELF signature.");
        }

        // Prove the complete executable range is available before the launcher
        // advertises a Play action. Only a 1 MiB scratch buffer is retained;
        // the executable remains in the selected original package.
        std::array<std::uint8_t, 1024 * 1024> executable_probe{};
        for (std::uint64_t offset = 0; offset < eboot->second.size;) {
            const auto requested = static_cast<std::size_t>(
                std::min<std::uint64_t>(
                    executable_probe.size(), eboot->second.size - offset));
            const auto obtained = m_filesystem->read_at(
                eboot->second.id,
                offset,
                std::span<std::uint8_t>(executable_probe).first(requested));
            if (obtained != requested) {
                throw abrj::PackageFilesystemError(
                    "PS5 package eboot.bin contains a range the current NAPS decoder cannot read.");
            }
            offset += obtained;
        }
    }

    std::optional<Entry> Find(std::string_view member) override {
        try {
            if (!abrj::is_safe_package_relative_path(member, true)) {
                return {};
            }
            const auto found = m_entries_by_path.find(FoldAscii(member));
            if (found == m_entries_by_path.end()) {
                return {};
            }
            const auto& entry = found->second;
            return Entry{
                entry.id,
                entry.kind == abrj::PackageEntryKind::File ? entry.size : 0,
                entry.kind == abrj::PackageEntryKind::File
            };
        } catch (...) {
            return {};
        }
    }

    std::vector<ArchiveDirEntry> List(std::string_view member) override {
        try {
            if (!abrj::is_safe_package_relative_path(member, true)) {
                return {};
            }
            const auto found = m_entries_by_path.find(FoldAscii(member));
            if (found == m_entries_by_path.end() ||
                found->second.kind != abrj::PackageEntryKind::Directory) {
                return {};
            }

            std::vector<ArchiveDirEntry> result;
            for (const auto& child : m_filesystem->list(found->second.path)) {
                const auto separator = child.path.find_last_of('/');
                const auto name = separator == std::string::npos
                    ? child.path
                    : child.path.substr(separator + 1);
                result.push_back({
                    name,
                    child.kind == abrj::PackageEntryKind::File
                });
            }
            return result;
        } catch (...) {
            return {};
        }
    }

    uint64_t Read(
        const uint64_t id,
        const uint64_t offset,
        const uint32_t size,
        void* data) override {
        if (size == 0) return 0;
        if (data == nullptr) return 0;
        const auto found = m_entries_by_id.find(id);
        if (found == m_entries_by_id.end() ||
            found->second.kind != abrj::PackageEntryKind::File) {
            return 0;
        }

        try {
            auto destination = std::span<std::uint8_t>(
                static_cast<std::uint8_t*>(data), size);
            return static_cast<uint64_t>(m_filesystem->read_at(
                id, offset, destination));
        } catch (...) {
            return 0;
        }
    }

private:
    std::shared_ptr<const abrj::IReadOnlyPackageFileSystem> m_filesystem;
    std::unordered_map<std::string, abrj::PackageEntryInfo> m_entries_by_path;
    std::unordered_map<uint64_t, abrj::PackageEntryInfo> m_entries_by_id;
};

} // namespace

std::shared_ptr<ArchiveReader> OpenPs5PkgArchive(
    const std::filesystem::path& path) {
    if (!IsPackageExtension(path)) {
        return {};
    }

    try {
        auto source = std::make_shared<abrj::ReadOnlyFileByteSource>(path);
        auto mounted = abrj::mount_naps_application_package(
            source, abrj::make_platform_naps_block_decoder());
        // Do not expose a Play candidate unless every application file can be
        // served by the currently configured decoder. This is a metadata-only
        // CBlock preflight and avoids discovering compressed assets only after
        // a guest has started reading them.
        mounted.application_filesystem->require_directly_readable_files();
        return std::make_shared<Ps5PkgArchiveReader>(
            std::move(mounted.filesystem));
    } catch (const std::exception&) {
        // File extension is only a hint. Malformed, encrypted, or unsupported
        // package variants must fail archive opening instead of masquerading
        // as a playable game.
        return {};
    } catch (...) {
        return {};
    }
}

} // namespace Common
