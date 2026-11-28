using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using ProsperoPkgTool.Compression;

namespace KytyKraken;

public static unsafe class NativeApi
{
    private const int AbiVersionValue = 1;

    [UnmanagedCallersOnly(
        EntryPoint = "kyty_kraken_abi_version",
        CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int AbiVersion() => AbiVersionValue;

    [UnmanagedCallersOnly(
        EntryPoint = "kyty_kraken_decode_block",
        CallConvs = [typeof(CallConvCdecl)])]
    public static int DecodeBlock(
        byte* source,
        int sourceLength,
        int codecFlags,
        int evenCompressedLength,
        byte* destination,
        int destinationLength)
    {
        if (source == null || destination == null ||
            sourceLength <= 0 || sourceLength > KrakenDecoder.MaxBlockSize ||
            destinationLength <= 0 || destinationLength > KrakenDecoder.MaxBlockSize ||
            codecFlags < 0 || codecFlags > 0x7f ||
            evenCompressedLength < 0 || evenCompressedLength > sourceLength)
        {
            return (int)KrakenDecoder.KrakenDecodeStatus.Malformed;
        }

        try
        {
            return (int)KrakenDecoder.DecodeBlock(
                new ReadOnlySpan<byte>(source, sourceLength),
                codecFlags,
                evenCompressedLength,
                new Span<byte>(destination, destinationLength));
        }
        catch
        {
            // Exceptions must never cross the unmanaged ABI boundary.
            return (int)KrakenDecoder.KrakenDecodeStatus.Malformed;
        }
    }
}
