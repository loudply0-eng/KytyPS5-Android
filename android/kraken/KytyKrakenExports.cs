using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using ProsperoPkgTool.Compression;

namespace KytyKraken;

public static unsafe class Exports
{
    public const int ApiVersionValue = 1;

    [UnmanagedCallersOnly(
        EntryPoint = "kyty_kraken_api_version",
        CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int ApiVersion() => ApiVersionValue;

    // Returns KrakenDecodeStatus: 0=success, 1=malformed,
    // 2=unsupported entropy, 3=unsupported excess mode.
    // No managed exception is allowed to cross the native ABI boundary.
    [UnmanagedCallersOnly(
        EntryPoint = "kyty_kraken_decode_block",
        CallConvs = new[] { typeof(CallConvCdecl) })]
    public static int DecodeBlock(
        byte* payload,
        int payloadLength,
        int flags,
        int firstChunkCompressedLength,
        byte* output,
        int outputLength)
    {
        if (payloadLength < 0 || outputLength < 0 ||
            payloadLength > KrakenDecoder.MaxBlockSize ||
            outputLength <= 0 || outputLength > KrakenDecoder.MaxBlockSize ||
            payload == null || output == null)
        {
            return (int)KrakenDecoder.KrakenDecodeStatus.Malformed;
        }

        try
        {
            return (int)KrakenDecoder.DecodeBlock(
                new ReadOnlySpan<byte>(payload, payloadLength),
                flags,
                firstChunkCompressedLength,
                new Span<byte>(output, outputLength));
        }
        catch
        {
            return (int)KrakenDecoder.KrakenDecodeStatus.Malformed;
        }
    }
}
