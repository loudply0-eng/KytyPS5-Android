#include "abrj/naps_application_filesystem.hpp"
#include "common/archive.h"
#include "common/file.h"
#include "common/nativeKrakenDecoder.h"

#include <algorithm>
#include <chrono>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <utility>
namespace {

void require(const bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void put_be32(std::vector<std::uint8_t>& bytes, const std::size_t offset,
              const std::uint32_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value >> 24);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 16);
    bytes[offset + 2] = static_cast<std::uint8_t>(value >> 8);
    bytes[offset + 3] = static_cast<std::uint8_t>(value);
}

void put_be64(std::vector<std::uint8_t>& bytes, const std::size_t offset,
              const std::uint64_t value) {
    for (std::size_t index = 0; index < 8; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>(
            value >> ((7 - index) * 8));
    }
}

void put_le16(std::vector<std::uint8_t>& bytes, const std::size_t offset,
              const std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
}

void put_le32(std::vector<std::uint8_t>& bytes, const std::size_t offset,
              const std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>(value >> (index * 8));
    }
}

void put_le64(std::vector<std::uint8_t>& bytes, const std::size_t offset,
              const std::uint64_t value) {
    for (std::size_t index = 0; index < 8; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>(value >> (index * 8));
    }
}


class IdentityNapsDecoder final : public abrj::INapsBlockDecoder {
public:
    bool decode_kraken_block(
        const std::span<const std::uint8_t> encoded,
        const std::uint8_t,
        const std::uint32_t,
        const std::span<std::uint8_t> decoded_output) const override {
        if (encoded.size() != decoded_output.size()) return false;
        std::copy(encoded.begin(), encoded.end(), decoded_output.begin());
        return true;
    }
};

class MemoryByteSource final : public abrj::IReadOnlyByteSource {
public:
    explicit MemoryByteSource(std::vector<std::uint8_t> bytes)
        : bytes_(std::move(bytes)) {}

    [[nodiscard]] std::uint64_t size() const noexcept override {
        return bytes_.size();
    }

    [[nodiscard]] std::size_t read_at(
        const std::uint64_t offset,
        const std::span<std::uint8_t> destination) const override {
        if (destination.empty() || offset >= bytes_.size()) return 0;
        const auto available = bytes_.size() - static_cast<std::size_t>(offset);
        const auto count = std::min(available, destination.size());
        std::copy_n(bytes_.data() + static_cast<std::size_t>(offset),
                    count, destination.data());
        return count;
    }

private:
    std::vector<std::uint8_t> bytes_;
};

std::vector<std::uint8_t> make_inner_image() {
    constexpr std::size_t naps_block_size = 0x40000;
    constexpr std::size_t metadata_base = naps_block_size;
    constexpr std::size_t inner_metadata_block_size = 0x10000;
    constexpr std::size_t inode_table = metadata_base + inner_metadata_block_size;
    constexpr std::size_t root_directory = 2 * naps_block_size;
    constexpr std::size_t uroot_directory = root_directory + 0x1000;
    constexpr std::size_t eboot_data = 3 * naps_block_size;
    constexpr std::string_view eboot = "\x7f" "ELF NAPS-APP0-EBOOT-PAYLOAD\n";

    std::vector<std::uint8_t> image(4 * naps_block_size, 0);

    // Inner PFS logical superblock. NAPS uses it to locate the special
    // 0xA8-byte inode table, which is not the generic PFS inode layout.
    put_le64(image, metadata_base + 0x00, 2);
    put_le64(image, metadata_base + 0x08, 20130315);
    put_le32(image, metadata_base + 0x20, inner_metadata_block_size);
    put_le64(image, metadata_base + 0x30, 3);

    const auto write_node = [&](const std::size_t inode,
                                const std::uint16_t mode,
                                const std::uint64_t size,
                                const std::uint64_t offset) {
        const auto base = inode_table + inode * 0xa8;
        put_le16(image, base, mode);
        put_le64(image, base + 0x08, size);
        put_le64(image, base + 0x60, offset);
    };

    constexpr std::string_view uroot_name = "uroot";
    constexpr std::string_view eboot_name = "eboot.bin";
    constexpr std::size_t uroot_name_size = uroot_name.size() + 1;
    constexpr std::size_t eboot_name_size = eboot_name.size() + 1;
    constexpr std::size_t root_record_size = 16 + uroot_name_size;
    constexpr std::size_t app_record_size = 16 + eboot_name_size;

    // Inode 0 is the metadata root; inode 1 is the exported uroot application
    // directory; inode 2 is eboot.bin.
    write_node(0, 0x4000, root_record_size, root_directory);
    write_node(1, 0x4000, app_record_size, uroot_directory);
    write_node(2, 0x8000, eboot.size(), eboot_data);

    // Root directory -> uroot directory.
    put_le32(image, root_directory + 0x00, 1); // inode
    put_le32(image, root_directory + 0x04, 3); // directory
    put_le32(image, root_directory + 0x08, uroot_name_size);
    put_le32(image, root_directory + 0x0c, root_record_size);
    std::copy(uroot_name.begin(), uroot_name.end(),
              image.begin() + static_cast<std::ptrdiff_t>(root_directory + 16));
    image[root_directory + 16 + uroot_name.size()] = 0;

    // uroot -> eboot.bin.
    put_le32(image, uroot_directory + 0x00, 2); // inode
    put_le32(image, uroot_directory + 0x04, 2); // file
    put_le32(image, uroot_directory + 0x08, eboot_name_size);
    put_le32(image, uroot_directory + 0x0c, app_record_size);
    std::copy(eboot_name.begin(), eboot_name.end(),
              image.begin() + static_cast<std::ptrdiff_t>(uroot_directory + 16));
    image[uroot_directory + 16 + eboot_name.size()] = 0;

    std::copy(eboot.begin(), eboot.end(),
              image.begin() + static_cast<std::ptrdiff_t>(eboot_data));
    return image;
}

void put_u40(std::vector<std::uint8_t>& bytes, const std::size_t offset,
             const std::uint64_t value);

std::vector<std::uint8_t> make_layout(const bool compressed_eboot = false) {
    // NAPS: two file-index entries, four logical 256 KiB blocks and six
    // CBlock records. U2C begins at 0x22 and CBlocks begin at 0x2c.
    std::vector<std::uint8_t> layout(98, 0);
    const std::uint64_t first = (4ull << 32) | 1ull;
    const std::uint64_t second = 4ull << 24;
    put_le64(layout, 0, first);
    put_le64(layout, 8, second);

    // Inner PFS metadata at 0x40000 and the uroot directory at 0x80000.
    put_u40(layout, 16, 0x40000);
    put_u40(layout, 22, 0x80000);

    // U2C base CBlock=1; logical blocks 1, 2 and 3 resolve to CBlocks 2, 3
    // and 4 respectively.
    layout[34] = 1;
    layout[37] = 1;
    layout[38] = 2;
    layout[39] = 3;
    for (std::size_t index = 40; index < 44; ++index) layout[index] = 3;

    constexpr std::string_view eboot = "\x7f" "ELF NAPS-APP0-EBOOT-PAYLOAD\n";

    // CBlock 0 is the run base. CBlocks 1..3 carry the logical metadata
    // blocks. CBlock 4 is the separate eboot.bin record at logical offset
    // 0xC0000; its doubled UOffset selector is zero. CBlock 5 marks the
    // complete verbatim eboot.bin range.
    put_le64(layout, 44, 1ull << 18);
    put_le64(layout, 44 + 4 * 9, 0);
    put_le64(layout, 44 + 5 * 9, compressed_eboot ? 8 : eboot.size());
    return layout;
}

class TemporaryPackage final {
public:
    explicit TemporaryPackage(
        const std::vector<std::uint8_t>& bytes,
        const std::string& extension = ".pkg") {
        const auto serial = std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count());
        path_ = std::filesystem::temp_directory_path() /
                ("kyty-ps5-pkg-archive-" + serial + extension);
        std::ofstream output(path_, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("could not create full NAPS package fixture");
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output) throw std::runtime_error("could not write full NAPS package fixture");
    }

    ~TemporaryPackage() {
        std::error_code error;
        std::filesystem::remove(path_, error);
    }

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

void put_u40(std::vector<std::uint8_t>& bytes, const std::size_t offset,
             const std::uint64_t value) {
    for (std::size_t index = 0; index < 5; ++index) {
        bytes[offset + index] = static_cast<std::uint8_t>(value >> (index * 8));
    }
}

std::vector<std::uint8_t> make_cnt_metadata() {
    constexpr std::size_t header_size = 0x5a0;
    constexpr std::size_t table_offset = header_size;
    constexpr std::size_t entry_count = 2;
    constexpr std::size_t body_offset =
        table_offset + entry_count * 0x20;
    std::string names(1, static_cast<char>(0));
    names += "param.json";
    names.push_back(static_cast<char>(0));
    const std::string param_json =
        R"({"titleId":"PPSA00000","contentVersion":"01.00","localizedParameters":{"defaultLanguage":"en-US","en-US":{"titleName":"ABRJ PKG Fixture"}}})";
    const auto body_size = names.size() + param_json.size();

    std::vector<std::uint8_t> cnt(body_offset + body_size, 0);
    cnt[0] = 0x7f;
    cnt[1] = 'C';
    cnt[2] = 'N';
    cnt[3] = 'T';
    put_be32(cnt, 0x10, entry_count);
    put_be32(cnt, 0x18, table_offset);
    put_be64(cnt, 0x20, body_offset);
    put_be64(cnt, 0x28, body_size);

    // ENTRY_NAMES record.
    put_be32(cnt, table_offset + 0x00, 0x0200);
    put_be32(cnt, table_offset + 0x04, 0);
    put_be32(cnt, table_offset + 0x08, 0);
    put_be32(cnt, table_offset + 0x10, body_offset);
    put_be32(cnt, table_offset + 0x14, names.size());

    // The known param.json record is exported as sce_sys/param.json.
    const auto param_record = table_offset + 0x20;
    put_be32(cnt, param_record + 0x00, 0x2000);
    put_be32(cnt, param_record + 0x04, 1);
    put_be32(cnt, param_record + 0x08, 0);
    put_be32(cnt, param_record + 0x10, body_offset + names.size());
    put_be32(cnt, param_record + 0x14, param_json.size());

    std::copy(names.begin(), names.end(),
              cnt.begin() + static_cast<std::ptrdiff_t>(body_offset));
    std::copy(param_json.begin(), param_json.end(),
              cnt.begin() + static_cast<std::ptrdiff_t>(body_offset + names.size()));
    return cnt;
}

std::vector<std::uint8_t> make_complete_naps_fih(
    const bool compressed_eboot = false) {
    constexpr std::size_t block_size = 0x10000;
    constexpr std::size_t pfs_offset = 0x10000;
    constexpr std::size_t pfs_size = 24 * block_size;
    constexpr std::size_t inner_image_size = 4 * 0x40000;
    constexpr std::size_t superblock_relative = 20 * block_size;
    constexpr std::size_t superblock_absolute =
        pfs_offset + superblock_relative;
    constexpr std::size_t inode_table_absolute =
        pfs_offset + 21 * block_size;
    constexpr std::size_t directory_block = 22;
    constexpr std::size_t layout_block = 23;
    constexpr std::size_t inode_size = 0x2c8;
    constexpr std::size_t cnt_offset = pfs_offset + pfs_size;
    const auto cnt = make_cnt_metadata();
    const auto cnt_size = cnt.size();

    const auto inner_image = make_inner_image();
    const auto layout = make_layout(compressed_eboot);
    require(inner_image.size() == inner_image_size,
            "NAPS fixture inner image has four 256 KiB blocks");

    std::vector<std::uint8_t> package(cnt_offset + cnt_size, 0);
    package[0] = 0x7f;
    package[1] = 'F';
    package[2] = 'I';
    package[3] = 'H';
    package[5] = 0x00; // Debug marker.
    put_le16(package, 0x06, 3);
    put_le64(package, 0x10, pfs_offset);
    put_le64(package, 0x18, pfs_size);
    put_le64(package, 0x20, superblock_absolute);
    put_le64(package, 0x58, cnt_offset);
    put_le64(package, 0xa0, cnt_size);

    // Data-first layout: inner image starts at outer PFS block zero. The
    // special outer superblock and inode table follow the 20-block image.
    std::copy(inner_image.begin(), inner_image.end(),
              package.begin() + static_cast<std::ptrdiff_t>(pfs_offset));
    std::copy(layout.begin(), layout.end(),
              package.begin() + static_cast<std::ptrdiff_t>(
                  pfs_offset + layout_block * block_size));

    put_le64(package, superblock_absolute + 0x00, 2);
    put_le64(package, superblock_absolute + 0x08, 20130315);
    put_le16(package, superblock_absolute + 0x1c, 0x0001);
    put_le32(package, superblock_absolute + 0x20, block_size);
    put_le64(package, superblock_absolute + 0x28, 24);
    put_le64(package, superblock_absolute + 0x30, 3);

    const auto root_name = std::string_view("pfs_image.dat");
    const auto layout_name = std::string_view("naps_pkg_layout.dat");
    const auto root_name_size = root_name.size() + 1;
    const auto layout_name_size = layout_name.size() + 1;
    const auto root_record_size = 16 + root_name_size;
    const auto layout_record_size = 16 + layout_name_size;

    // Special 0x2C8-byte NAPS outer inode table: root, inner image, layout.
    put_le16(package, inode_table_absolute + 0x00, 0x4000);
    put_le64(package, inode_table_absolute + 0x08,
             root_record_size + layout_record_size);
    put_le32(package, inode_table_absolute + 0x84, directory_block);

    const auto pfs_inode = inode_table_absolute + inode_size;
    put_le16(package, pfs_inode + 0x00, 0x8000);
    put_le64(package, pfs_inode + 0x08, inner_image_size);
    put_le32(package, pfs_inode + 0x84, 0);

    const auto layout_inode = inode_table_absolute + 2 * inode_size;
    put_le16(package, layout_inode + 0x00, 0x8000);
    put_le64(package, layout_inode + 0x08, layout.size());
    put_le32(package, layout_inode + 0x84, layout_block);

    const auto directory_absolute =
        pfs_offset + directory_block * block_size;
    put_le32(package, directory_absolute + 0x00, 1);
    put_le32(package, directory_absolute + 0x04, 2);
    put_le32(package, directory_absolute + 0x08,
             static_cast<std::uint32_t>(root_name_size));
    put_le32(package, directory_absolute + 0x0c,
             static_cast<std::uint32_t>(root_record_size));
    std::copy(root_name.begin(), root_name.end(),
              package.begin() + static_cast<std::ptrdiff_t>(
                  directory_absolute + 16));
    package[directory_absolute + 16 + root_name.size()] = 0;

    const auto second_record = root_record_size;
    put_le32(package, directory_absolute + second_record + 0x00, 2);
    put_le32(package, directory_absolute + second_record + 0x04, 2);
    put_le32(package, directory_absolute + second_record + 0x08,
             static_cast<std::uint32_t>(layout_name_size));
    put_le32(package, directory_absolute + second_record + 0x0c,
             static_cast<std::uint32_t>(layout_record_size));
    std::copy(layout_name.begin(), layout_name.end(),
              package.begin() + static_cast<std::ptrdiff_t>(
                  directory_absolute + second_record + 16));
    package[directory_absolute + second_record + 16 + layout_name.size()] = 0;

    std::copy(cnt.begin(), cnt.end(),
              package.begin() + static_cast<std::ptrdiff_t>(cnt_offset));
    return package;
}

void test_complete_fih_to_app0_mount() {
    const auto package_bytes = make_complete_naps_fih();
    TemporaryPackage fixture(package_bytes);
    auto source = std::make_shared<abrj::ReadOnlyFileByteSource>(fixture.path());
    auto mounted = abrj::mount_naps_application_package(source);

    require(mounted.outer.container.metadata.pfs_mode == 0x0001,
            "select special NAPS outer inode parser from PFS mode");
    require(mounted.outer.inner_image_size == 0x100000,
            "bound data-first pfs_image.dat without overlap with outer metadata");
    require(mounted.logical_image->logical_size() == 0x100000,
            "mount four logical NAPS blocks");
    const auto eboot = mounted.filesystem->stat("eboot.bin");
    constexpr std::string_view expected = "\x7f" "ELF NAPS-APP0-EBOOT-PAYLOAD\n";
    require(eboot && eboot->size == expected.size(),
            "compose FIH, outer NAPS, U2C/CBlock and uroot app filesystem");

    std::array<std::uint8_t, 12> bytes{};
    require(mounted.filesystem->read_at(eboot->id, 2, bytes) == bytes.size(),
            "read eboot directly through the complete original-package chain");
    require(std::equal(bytes.begin(), bytes.end(),
                       expected.begin() + 2),
            "composed mount returns exact logical application bytes");

    const auto param = mounted.filesystem->stat("sce_sys/param.json");
    require(mounted.cnt_filesystem && param &&
            param->kind == abrj::PackageEntryKind::File,
            "merge CNT param.json into the virtual app0 filesystem");
    std::array<std::uint8_t, 2> param_bytes{};
    require(mounted.filesystem->read_at(param->id, 0, param_bytes) ==
                param_bytes.size(),
            "read CNT-backed param.json from the merged app0 view");
    require(param_bytes[0] == '{' && param_bytes[1] == '"',
            "merged CNT param.json bytes remain backed by the original package");

    // The returned app0 filesystem must retain every source-backed layer even
    // after the aggregate mount and caller's direct source handle are released.
    auto retained_app0 = mounted.filesystem;
    mounted = abrj::NapsApplicationMount{};
    source.reset();

    const auto retained_eboot = retained_app0->stat("eboot.bin");
    require(retained_eboot.has_value(),
            "app0 remains indexed after releasing the aggregate mount object");
    std::array<std::uint8_t, 8> retained_bytes{};
    require(retained_app0->read_at(
                retained_eboot->id, 1, retained_bytes) == retained_bytes.size(),
            "app0 retains the original PKG byte source after mount release");
    require(std::equal(retained_bytes.begin(), retained_bytes.end(),
                       expected.begin() + 1),
            "retained app0 read still resolves through NAPS source-backed views");

    const auto retained_param = retained_app0->stat("sce_sys/param.json");
    require(retained_param.has_value(),
            "CNT overlay entry remains indexed after releasing the aggregate mount");
    std::array<std::uint8_t, 2> retained_param_bytes{};
    require(retained_app0->read_at(
                retained_param->id, 0, retained_param_bytes) ==
                retained_param_bytes.size() &&
            retained_param_bytes[0] == '{' &&
            retained_param_bytes[1] == '"',
            "CNT payload remains backed by the original package after mount release");
}

void test_kyty_archive_registry_reads_original_pkg() {
    const auto package_bytes = make_complete_naps_fih();
    TemporaryPackage pkg(package_bytes);

    require(Common::IsSupportedArchive(pkg.path()),
            "Kyty archive registry recognizes a .pkg path");
    auto reader = Common::OpenArchive(pkg.path());
    require(reader != nullptr,
            "Kyty opens a supported PS5 PKG through Common::OpenArchive");

    const auto root = Common::MakeArchivePath(pkg.path());
    const auto eboot_info = Common::File::GetInfo(root / "eboot.bin");
    constexpr std::string_view expected_eboot = "\x7f" "ELF NAPS-APP0-EBOOT-PAYLOAD\n";
    require(eboot_info && eboot_info->is_file &&
                eboot_info->size == expected_eboot.size(),
            "Kyty archive API exposes the root app0 eboot.bin metadata");

    Common::File eboot(root / "eboot.bin", Common::File::Mode::Read);
    require(!eboot.IsInvalid(),
            "Kyty opens eboot.bin through its normal Common::File path");
    require(eboot.Seek(2), "seek within the virtual PKG-backed eboot.bin");
    std::array<char, 12> eboot_bytes{};
    std::uint32_t eboot_read = 0;
    eboot.Read(eboot_bytes.data(), static_cast<std::uint32_t>(eboot_bytes.size()),
               &eboot_read);
    require(eboot_read == eboot_bytes.size() &&
                std::string_view(eboot_bytes.data(), eboot_bytes.size()) ==
                    expected_eboot.substr(2, eboot_bytes.size()),
            "Kyty reads eboot.bin ranges directly through the original PKG archive");

    Common::File param(root / "sce_sys" / "param.json", Common::File::Mode::Read);
    require(!param.IsInvalid(),
            "Kyty exposes CNT-backed sce_sys/param.json in the same virtual app0 tree");
    const auto json = param.ReadWholeBuffer();
    const std::string_view json_text(
        reinterpret_cast<const char*>(json.data()), json.size());
    require(json_text.find(R"("titleId":"PPSA00000")") !=
                std::string_view::npos &&
                json_text.find(R"("titleName":"ABRJ PKG Fixture")") !=
                std::string_view::npos &&
                json_text.find(R"("contentVersion":"01.00")") !=
                std::string_view::npos,
            "Kyty reads complete CNT title metadata for game-library identification");

    const auto entries = Common::File::GetDirEntries(root);
    require(std::any_of(entries.begin(), entries.end(), [](const auto& entry) {
                return entry.is_file && entry.name == "eboot.bin";
            }),
            "Kyty enumerates the package-backed root directory for /app0");

    reader.reset();
    eboot.Close();
    param.Close();

    TemporaryPackage fpkg(package_bytes, ".FPKG");
    require(Common::IsSupportedArchive(fpkg.path()),
            "Kyty archive registry recognizes uppercase .FPKG");
    const auto fpkg_root = Common::MakeArchivePath(fpkg.path());
    Common::File fpkg_eboot(fpkg_root / "eboot.bin", Common::File::Mode::Read);
    require(!fpkg_eboot.IsInvalid(),
            "Kyty opens an uppercase .FPKG using the same app0 archive path");

    TemporaryPackage invalid_pkg({0x01, 0x02, 0x03, 0x04});
    require(Common::IsSupportedArchive(invalid_pkg.path()) &&
                Common::OpenArchive(invalid_pkg.path()) == nullptr,
            "extension alone never makes an invalid file a readable PS5 package");

    TemporaryPackage compressed_pkg(make_complete_naps_fih(true));
    require(Common::IsSupportedArchive(compressed_pkg.path()) &&
                Common::OpenArchive(compressed_pkg.path()) == nullptr,
            "do not expose a Play candidate when any app0 file needs an unavailable NAPS decoder");
}

void test_kraken_codec_flags_follow_even_odd_selectors() {
    require(abrj::naps_kraken_codec_flags(0x06, 0x06) == 0x33,
            "map Even/Odd selector bits 1 and 2 to both Kraken sub-chunk flags");
    require(abrj::naps_kraken_codec_flags(0x04, 0x02) == 0x12,
            "map each sub-chunk selector independently into its flag nibble");
    require(abrj::naps_kraken_codec_flags(0x01, 0x01) == 0,
            "do not leak selector bit zero or adjacent NAPS fields into Kraken flags");
}

#if defined(_WIN32)
void test_native_kraken_decoder_plugin_and_raw_entropy_vector() {
    auto decoder = Common::CreateNativeKrakenDecoder();
    require(decoder != nullptr,
            "load the NativeAOT Kraken decoder beside the Windows test executable");

    constexpr std::array<std::uint8_t, 10> encoded{
        0x80, 0x08, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88
    };
    constexpr std::array<std::uint8_t, 8> expected{
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88
    };
    std::array<std::uint8_t, 8> decoded{};
    require(decoder->decode_kraken_block(encoded, 0, 0, decoded),
            "decode a known-answer raw/memcpy Kraken entropy block through the native ABI");
    require(decoded == expected,
            "native Kraken decoder returns exact bytes for the known-answer vector");
}
#endif

void test_mount_uroot_and_read_eboot() {
    auto image = std::make_shared<MemoryByteSource>(make_inner_image());
    auto layout = std::make_shared<MemoryByteSource>(make_layout());
    auto logical = abrj::NapsLayoutReader::open(image, layout);
    auto filesystem = abrj::NapsApplicationFilesystem::mount(logical);

    const auto root = filesystem->stat("");
    require(root && root->kind == abrj::PackageEntryKind::Directory,
            "expose virtual app root");
    const auto eboot = filesystem->stat("eboot.bin");
    constexpr std::string_view expected = "\x7f" "ELF NAPS-APP0-EBOOT-PAYLOAD\n";
    require(eboot && eboot->kind == abrj::PackageEntryKind::File &&
            eboot->size == expected.size(),
            "index eboot.bin beneath uroot as virtual app root");

    const auto entries = filesystem->list("");
    require(entries.size() == 1 && entries[0].path == "eboot.bin",
            "list direct root application files");

    std::array<std::uint8_t, 9> range{};
    constexpr std::uint64_t offset = 4;
    require(filesystem->read_at(eboot->id, offset, range) == range.size(),
            "read unaligned eboot range through NAPS block reader");
    require(std::equal(range.begin(), range.end(),
                       expected.begin() + static_cast<std::ptrdiff_t>(offset)),
            "eboot range matches inner application data");

    std::array<std::uint8_t, 64> tail{};
    require(filesystem->read_at(eboot->id, eboot->size - 2, tail) == 2,
            "clamp eboot read at EOF");
    require(filesystem->read_at(eboot->id, eboot->size, tail) == 0,
            "return zero at eboot EOF");

    bool traversal_rejected = false;
    try {
        (void)filesystem->stat("../outside.bin");
    } catch (const std::invalid_argument&) {
        traversal_rejected = true;
    }
    require(traversal_rejected,
            "reject traversal in virtual application tree");
}

} // namespace

int main() {
#if defined(_WIN32)
    test_native_kraken_decoder_plugin_and_raw_entropy_vector();
#endif
    test_kraken_codec_flags_follow_even_odd_selectors();
    test_complete_fih_to_app0_mount();
    test_kyty_archive_registry_reads_original_pkg();
    test_mount_uroot_and_read_eboot();
    std::cout << "All NAPS application filesystem tests passed.\n";
    return 0;
}
