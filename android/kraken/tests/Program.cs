using ProsperoPkgTool.Compression;

static void Require(bool condition, string message)
{
    if (!condition) throw new InvalidOperationException(message);
}

// DecodeBytes type 0: a short-form raw array with a 12-bit source length of 3.
byte[] encodedRaw = [0x80, 0x03, (byte)'P', (byte)'K', (byte)'G'];
byte[] output = new byte[3];
var decoded = KrakenDecoder.DecodeBlock(encodedRaw, flags: 0, firstChunkComp: 0, dst: output);
Require(decoded == KrakenDecoder.KrakenDecodeStatus.Success, "raw entropy array should decode");
Require(output.SequenceEqual("PKG"u8.ToArray()), "raw entropy output must match the source payload");

// Entropy type 1 (TANS) is deliberately unsupported, never treated as raw data.
byte[] encodedTans = [0x90, 0x01, 0x00, 0x00];
byte[] tansOutput = new byte[1];
var tans = KrakenDecoder.DecodeBlock(encodedTans, flags: 0, firstChunkComp: 0, dst: tansOutput);
Require(tans == KrakenDecoder.KrakenDecodeStatus.UnsupportedEntropy,
    "TANS entropy must be reported as unsupported");

Console.WriteLine("Kraken decoder smoke tests passed (raw type 0; TANS type 1 rejected).");
