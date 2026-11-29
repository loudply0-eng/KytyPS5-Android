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

dotnet publish "$ROOT/android/kraken/KytyKrakenNativeAot.csproj" \
  --configuration Release \
  --runtime linux-bionic-arm64 \
  --output "$OUTPUT" \
  -p:DisableUnsupportedError=true \
  -p:PublishAotUsingRuntimePack=true

PLUGIN="$OUTPUT/libkyty_kraken.so"
test -s "$PLUGIN"
"$READELF" -h "$PLUGIN" | grep -Eq 'Machine:[[:space:]]+AArch64'
"$NM" -D --defined-only "$PLUGIN" | grep -F "kyty_kraken_api_version"
"$NM" -D --defined-only "$PLUGIN" | grep -F "kyty_kraken_decode_block"

"$CXX" -shared -fPIC -O2 -std=c++20 -static-libstdc++ \
  -Wl,-soname,libkyty_kraken_jni.so \
  "$ROOT/android/kraken/kraken_jni.cpp" \
  -o "$OUTPUT/libkyty_kraken_jni.so"

"$READELF" -h "$OUTPUT/libkyty_kraken_jni.so" | grep -Eq 'Machine:[[:space:]]+AArch64'
"$NM" -D --defined-only "$OUTPUT/libkyty_kraken_jni.so" | grep -F "Java_com_kytyps5_android_library_KrakenNative_decodeBlock"

printf 'Built ARM64 decoder plug-ins:\n'
ls -lh "$OUTPUT/libkyty_kraken.so" "$OUTPUT/libkyty_kraken_jni.so"
