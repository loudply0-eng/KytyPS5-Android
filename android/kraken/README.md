# Android ARM64 Kraken decoder

This optional native plug-in wraps the clean-room Kraken decoder from
[pearlxcore/ProsperoPkgTool](https://github.com/pearlxcore/ProsperoPkgTool)
using .NET NativeAOT for the Android Bionic ARM64 ABI.

It exports a small C ABI:
- `kyty_kraken_api_version()`
- `kyty_kraken_decode_block(payload, payloadLength, flags, firstChunkCompressedLength, output, outputLength)`

The plug-in is loaded with `dlopen`; if it is missing or has an incompatible ABI,
the emulator keeps the existing fail-closed uncompressed-only package path.

## Current decoder coverage

The referenced decoder currently implements raw/memcpy entropy arrays (type 0)
and Huffman arrays (types 2 and 4). It explicitly rejects TANS (1), RLE (3),
and recursive (5) entropy arrays. Therefore this is **partial Kraken decoding**,
not universal NAPS or all-game PKG support. The PS5 NAPS outer PFS also remains
limited to the currently implemented unencrypted Debug/Homebrew layout, and
encrypted Retail PFS / protected keys / licences are not handled.

The NAPS Even/Odd selector bits are translated explicitly into the decoder's
newLZ and literal-mode flags. Nonzero KDE predictor modes are rejected until
their semantics have a separately verified implementation.

## Build

The build uses the Android NDK clang toolchain and the .NET 10 NativeAOT
`linux-bionic-arm64` runtime pack. NativeAOT Bionic publishing is an experimental,
limited Android integration path; keep the plug-in optional until device smoke
tests confirm loading and decoding on the target Android versions.

The decoder source and its MIT license are retained in
`third_party/ProsperoPkgTool-Kraken/`.
