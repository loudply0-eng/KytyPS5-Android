# Windows Kyty: direct PS5 PKG / FPKG archive path

## What is connected

The desktop Kyty archive registry now recognizes `.pkg` and `.fpkg` alongside
ZAR and exFAT images. The new backend uses the same `Common::ArchiveReader`
contract already used by the launcher and guest filesystem:

- opens the selected original package read-only;
- mounts the readable FIH/NAPS application tree and unencrypted CNT metadata;
- exposes the virtual application root through archive paths;
- serves file ranges from the original package for `/app0`;
- requires a non-empty root `eboot.bin` (up to 512 MiB), accepts only ELF or known SELF magic, and streams the complete executable through a 1 MiB scratch buffer;
- preflights every indexed application file's NAPS block map without reading its payload. If any file requires a Kraken decoder that is not present, the archive is rejected before the launcher lists a game or enables Play.

The existing desktop launcher scans supported archives, reads
`sce_sys/param.json` and `sce_sys/icon0.png` when available, creates the game
library entry and routes its existing Play action through `--game <archive>`.
The emulator's existing archive mount then maps that application tree to
`/app0`. No intermediate ZAR or extracted app directory is created.

## Scope and unsupported inputs

This implementation is a first direct-read path, not universal PS5 PKG
compatibility. It currently accepts only packages that the vendored read-only
FIH/NAPS/CNT readers can mount:

- structurally valid, readable debug FIH/NAPS layouts;
- unencrypted CNT entries;
- raw/stored NAPS ranges plus Kraken sub-blocks handled by the bundled Windows NativeAOT decoder. The decoder supports raw/memcpy and Huffman array types 2/4; TANS, RLE, recursive and other unsupported modes fail closed.

Retail/encrypted PFS data is rejected. Kraken-compressed or partial-verbatim NAPS application blocks that need
a decoder are rejected by the full-tree preflight because no verified
NAPS-compatible decoder is bundled in this change. The scanner reads only the
NAPS layout metadata for this check; it does not stream every game asset or
create an extracted copy. Kyty's current SELF loader also rejects compressed SELF segment
payloads; uncompressed SELF structures are recognized by the loader, but this
PR does not independently validate every SELF segment before the Play action. Other PKG/LIH variants, protected-key acquisition, DRM
circumvention, package installation, patch merging and SELF decryption are
not provided. A package being listed is not a claim that the title will boot
or be playable.

## Validation

`tests/Ps5PkgArchiveTests.cpp` constructs a synthetic FIH/NAPS package and
checks it using Kyty's public archive/file API: extension recognition,
`OpenArchive`, root enumeration, `eboot.bin` random-access reads,
`sce_sys/param.json` reads from CNT, uppercase `.FPKG`, and rejection of a
malformed file renamed to `.pkg`. This is a structural integration test; it
is not a real-game boot test.

The Windows desktop workflow is configured to run for pull requests targeting
`android-boot-wip`. The PR build compiles the launcher and PKG archive test,
then runs the PKG test. The synthetic test also verifies that a package whose
application file range is compressed is refused when no decoder is installed.
macOS and Linux release builds remain manual-only in this PR workflow path.
