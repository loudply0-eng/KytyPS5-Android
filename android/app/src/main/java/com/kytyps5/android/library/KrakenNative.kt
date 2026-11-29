package com.kytyps5.android.library

/**
 * Optional JNI facade for the packaged ARM64 NativeAOT Kraken decoder.
 *
 * The native bridge is deliberately loaded lazily. Devices/builds without the
 * optional decoder keep the previous fail-closed, uncompressed-only behaviour.
 */
internal object KrakenNative {
    @Volatile
    private var attempted = false

    @Volatile
    private var supported = false

    @Synchronized
    fun isAvailable(): Boolean {
        if (!attempted) {
            attempted = true
            supported = try {
                System.loadLibrary("kyty_kraken_jni")
                nativeApiVersion() == EXPECTED_API_VERSION
            } catch (_: LinkageError) {
                false
            } catch (_: SecurityException) {
                false
            }
        }
        return supported
    }

    fun decodeBlock(
        payload: ByteArray,
        flags: Int,
        firstChunkCompressedLength: Int,
        outputLength: Int,
    ): ByteArray? {
        if (!isAvailable() || payload.isEmpty() ||
            payload.size > MAX_BLOCK_SIZE ||
            outputLength !in 1..MAX_BLOCK_SIZE
        ) return null
        return try {
            decodeBlockNative(payload, flags, firstChunkCompressedLength, outputLength)
                ?.takeIf { it.size == outputLength }
        } catch (_: LinkageError) {
            null
        } catch (_: SecurityException) {
            null
        }
    }

    @JvmName("nativeApiVersion")
    private external fun nativeApiVersion(): Int

    @JvmName("decodeBlock")
    private external fun decodeBlockNative(
        payload: ByteArray,
        flags: Int,
        firstChunkCompressedLength: Int,
        outputLength: Int,
    ): ByteArray?

    private const val EXPECTED_API_VERSION = 1
    private const val MAX_BLOCK_SIZE = 0x40000
}
