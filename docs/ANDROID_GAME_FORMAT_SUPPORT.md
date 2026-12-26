# Android PS5 Game Format and Driver Support

This document describes what the launcher can recognize today. A file extension alone never proves that a game is installable or bootable.

## Game library formats

| Format | Discovery / validation | Launch status |
|---|---|---|
| Extracted game folder | Recognizes `sce_sys/param.json` or `sce_sys/param.sfo` (case-insensitive); reads title/title ID and resolves `sce_sys/icon0.png` case-insensitively | A visible per-game **Play** button calls the Kyty launch path; actual compatibility remains title/device dependent |
| `.zar` | Listed as a ZArchive image | Passed to the existing archive mount path |
| `.exfat` | Listed as an exFAT image | Passed to the existing exFAT mount path |
| `.img` | Listed only when a bounded content probe confirms a raw, MBR-partitioned, or GPT-partitioned exFAT volume | Passed to the exFAT mount path; arbitrary ISO/raw images are not accepted |
| `.pkg` / `.fpkg` | Validates FIH/CNT bounds; parses readable CNT metadata; for the supported unencrypted Debug/Homebrew NAPS layout, maps the inner application tree and preflights every indexed file plus the complete `eboot.bin` range | When preflight passes, sends the original package to Kyty's native `.pkg`/`.fpkg` archive reader for a read-only virtual `/app0` mount; no full extraction or install copy |

The game grid displays `icon0.png` when available; when the dump has no usable cover image it displays a title-initial fallback rather than a blank cover. The per-game Play button is enabled only for launchable entries.

For PKG/FPKG packages, the launcher can show the title, PS5 master data ID and cover when those CNT fields are plaintext. The cover is copied into app-private cache; encrypted or malformed image entries are ignored. The inspector reports outer-PFS discovery, NAPS mapping, storage classes, inner-PFS metadata and executable readability.

The Android build now bundles an optional ARM64 NativeAOT Kraken decoder for NAPS blocks. The direct-mount inspector can use it to read compressed NAPS ranges when the decoder reports success. Its current clean-room implementation supports raw/memcpy entropy arrays (type 0) and Huffman arrays (types 2 and 4); it deliberately rejects TANS (1), RLE (3), and recursive (5) arrays. Nonzero KDE predictor and shuffle modes remain rejected. If the native plug-in is absent or rejects a block, the reader fails closed.

The direct-mount button is offered only when the supported unencrypted Debug/Homebrew outer PFS is explicitly readable, the NAPS inner PFS metadata and the complete `eboot.bin` pass read/preflight checks, the optional decoder is available when Kraken blocks are encountered, and the indexed inner-PFS files are not PFSC-compressed. The executable must pass Kyty's current ELF64 x86-64 header/program-header checks, or be a recognized SELF container whose loadable segments are uncompressed and whose decompressed lengths match the referenced ELF program headers. During actual game loading, a later file can still use an unsupported Kraken entropy mode; such a read will fail rather than return guessed bytes. Once preflight passes, Kyty opens the original `.pkg` or `.fpkg` as a read-only virtual `/app0` filesystem without creating a full extracted game copy or intermediate ZAR. This is a preflight result, not a guarantee that a title will boot or be playable.

Retail/encrypted PFS, unsupported FIH/LIH variants, unsupported Kraken entropy modes, nonzero KDE/shuffle variants, PFSC-compressed inner files, compressed SELF segments, SELF decryption, package installation, patch merging, protected-key acquisition, licence processing and DRM circumvention remain unsupported. No claim of universal PKG support or real-game boot is made until legally obtained packages are tested on the target device.

Other formats such as ISO, CHD, CSO, ZIP/7z archives, and arbitrary BIN files are not claimed as supported by this change. Each additional format needs its own validated parser/mount path and tests; adding an extension to the scanner is not sufficient.

## Per-game GPU driver selection

Each game's settings now include three driver choices:

- **Auto (GPU-compatible):** selects an already-installed package that the driver's compatibility advisor marks recommended for the detected Adreno generation.
- **Use global:** follows the launcher's global GPU driver setting.
- **System driver or a named imported package:** explicit manual override for that game.

Auto mode is stored separately for each game's path. It does not silently download or install drivers. If GPU detection fails or no installed package is marked recommended, the selection falls back to the global choice. The advisor currently uses GPU-family and package-name/version hints; it is **not** a per-title benchmark database and cannot guarantee that one driver is best for a particular game.

A driver recommendation does not establish Vulkan initialization, successful game boot, or playable performance on a device. Those still require runtime tests on the target phone.
