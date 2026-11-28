# Shared ABRJ Kraken decoder

The Windows x64 ABRJ engine builds include a NativeAOT DLL adapter around the
clean-room Kraken decoder from ProsperoPkgTool.

- Upstream: https://github.com/pearlxcore/ProsperoPkgTool
- Source file: ProsperoPkgTool/Compression/KrakenDecoder.cs
- License: MIT; complete notice is in `licenses/ProsperoPkgTool-MIT.txt`
- This is not the proprietary Oodle SDK and it does not implement all Kraken
  entropy variants. The decoder supports raw/memcpy and Huffman array types 2
  and 4; TANS, RLE and recursive types fail closed.
- The source is compiled as a separate NativeAOT shared library so the
  C++ emulator does not depend on a managed .NET runtime at game-launch time.
- The current plugin exports engine-neutral ABI version 1 and a bounded 256 KiB block API.

This expands the readable debug FIH/NAPS subset. It does not decrypt encrypted
retail PFS, acquire protected keys, unwrap/decrypt SELF containers, or make
every FPKG compatible. Real-title boot remains a separate validation gate.
