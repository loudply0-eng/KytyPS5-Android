#!/usr/bin/env bash
set -Eeuo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
NDK="${ANDROID_NDK:-${ANDROID_NDK_HOME:-}}"
SDK_ROOT="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-}}"
OUTPUT="${1:-$ROOT/_Build/kraken-android}"
ABI="arm64-v8a"
API="31"

if [[ -z "$NDK" || ! -d "$NDK" ]]; then
  echo "ANDROID_NDK or ANDROID_NDK_HOME must point to an installed Android NDK." >&2
  exit 2
fi
if ! command -v dotnet >/dev/null 2>&1; then
  echo ".NET 10 SDK is required to build the optional NativeAOT decoder." >&2
  exit 2
fi

HOST_TAG="linux-x86_64"
TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/$HOST_TAG"
CXX="$TOOLCHAIN/bin/aarch64-linux-android${API}-clang++"
READELF="$TOOLCHAIN/bin/llvm-readelf"
NM="$TOOLCHAIN/bin/llvm-nm"

test -x "$CXX"
mkdir -p "$OUTPUT"
rm -f "$OUTPUT/libkyty_kraken.so" "$OUTPUT/libkyty_kraken_jni.so"

export PATH="$TOOLCHAIN/bin:$PATH"
export ANDROID_NDK_ROOT="$NDK"

# NativeAOT may publish the assembly-name .so without the Android lib prefix.
# Stage in a fresh directory so a stale output can never pass the ABI checks.
PUBLISH_DIR="$(mktemp -d "$OUTPUT/.nativeaot-publish.XXXXXX")"
trap 'rm -rf -- "$PUBLISH_DIR"' EXIT
dotnet publish "$ROOT/android/kraken/KytyKrakenNativeAot.csproj" \
  --configuration Release \
  --runtime linux-bionic-arm64 \
  --output "$PUBLISH_DIR" \
  -p:DisableUnsupportedError=true \
  -p:PublishAotUsingRuntimePack=true

candidates=()
for candidate in "$PUBLISH_DIR/kyty_kraken.so" "$PUBLISH_DIR/libkyty_kraken.so"; do
  if [[ -f "$candidate" && -s "$candidate" ]]; then
    candidates+=("$candidate")
  fi
done
if (( ${#candidates[@]} != 1 )); then
  echo "Expected exactly one NativeAOT Kraken shared library; published files:" >&2
  ls -la "$PUBLISH_DIR" >&2
  exit 1
fi
candidate="${candidates[0]}"
"$READELF" -h "$candidate" | grep -E 'Machine:[[:space:]]+AArch64'
"$READELF" -h "$candidate" | grep -E 'Type:[[:space:]]+DYN'
"$NM" -D --defined-only "$candidate" | grep -E '[[:space:]]kyty_kraken_api_version(@@?[^[:space:]]+)?$'
"$NM" -D --defined-only "$candidate" | grep -E '[[:space:]]kyty_kraken_decode_block(@@?[^[:space:]]+)?$'
PLUGIN="$OUTPUT/libkyty_kraken.so"
cp -- "$candidate" "$PLUGIN"
test -s "$PLUGIN"

"$CXX" -shared -fPIC -O2 -std=c++20 -static-libstdc++ \
  -Wl,-soname,libkyty_kraken_jni.so \
  "$ROOT/android/kraken/kraken_jni.cpp" \
  -o "$OUTPUT/libkyty_kraken_jni.so" -ldl

"$READELF" -h "$OUTPUT/libkyty_kraken_jni.so" | grep -E 'Machine:[[:space:]]+AArch64'
"$READELF" -h "$OUTPUT/libkyty_kraken_jni.so" | grep -E 'Type:[[:space:]]+DYN'
"$NM" -D --defined-only "$OUTPUT/libkyty_kraken_jni.so" | grep -E '[[:space:]]Java_com_kytyps5_android_library_KrakenNative_nativeDecodeBlock

printf 'Built ARM64 decoder plug-ins:\n'
ls -lh "$OUTPUT/libkyty_kraken.so" "$OUTPUT/libkyty_kraken_jni.so"

"$NM" -D --defined-only "$OUTPUT/libkyty_kraken_jni.so" | grep -E '[[:space:]]Java_com_kytyps5_android_library_KrakenNative_nativeApiVersion

printf 'Built ARM64 decoder plug-ins:\n'
ls -lh "$OUTPUT/libkyty_kraken.so" "$OUTPUT/libkyty_kraken_jni.so"


printf 'Built ARM64 decoder plug-ins:\n'
ls -lh "$OUTPUT/libkyty_kraken.so" "$OUTPUT/libkyty_kraken_jni.so"
