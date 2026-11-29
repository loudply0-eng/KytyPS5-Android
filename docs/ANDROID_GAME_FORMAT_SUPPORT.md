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

The direct-mount button is offered only when the supported Debug/Homebrew outer PFS is explicitly readable, every NAPS application file is directly readable, there are no Kraken blocks, all indexed inner-PFS files are uncompressed, and the complete `eboot.bin` range can be streamed. The executable must pass Kyty's current ELF64 x86-64 header/program-header checks, or be a recognized SELF container whose loadable segments are uncompressed and whose decompressed lengths match the referenced ELF program headers. This is intentionally fail-closed: encrypted Retail packages, Kraken/PFSC blocks, and compressed SELF segments are not advertised as playable. Once those gates pass, Kyty opens the selected original `.pkg` or `.fpkg` as a read-only virtual `/app0` filesystem; the game remains in the original package and no full extracted game directory or intermediate ZAR is created. This is a preflight result, not a guarantee that a title will boot or be playable.

Retail/encrypted PFS, unsupported FIH/LIH variants, Kraken-compressed or partial-verbatim NAPS blocks without a verified compatible decoder, PFSC-compressed inner files, SELF decryption, package installation, patch merging, protected-key acquisition, licence processing and DRM circumvention remain unsupported. A package is not offered for direct mount when any required file range cannot be read. No real-game boot or playable-performance claim is made until a legally obtained supported package is tested on the target device.

Other formats such as ISO, CHD, CSO, ZIP/7z archives, and arbitrary BIN files are not claimed as supported by this change. Each additional format needs its own validated parser/mount path and tests; adding an extension to the scanner is not sufficient.

## Per-game GPU driver selection

Each game's settings now include three driver choices:

- **Auto (GPU-compatible):** selects an already-installed package that the driver's compatibility advisor marks recommended for the detected Adreno generation.
- **Use global:** follows the launcher's global GPU driver setting.
- **System driver or a named imported package:** explicit manual override for that game.

Auto mode is stored separately for each game's path. It does not silently download or install drivers. If GPU detection fails or no installed package is marked recommended, the selection falls back to the global choice. The advisor currently uses GPU-family and package-name/version hints; it is **not** a per-title benchmark database and cannot guarantee that one driver is best for a particular game.

A driver recommendation does not establish Vulkan initialization, successful game boot, or playable performance on a device. Those still require runtime tests on the target phone.
