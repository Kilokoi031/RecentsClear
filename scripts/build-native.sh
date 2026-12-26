#!/usr/bin/env bash
# Rebuilds app/src/main/jniLibs/arm64-v8a/librecentsclear.so with the Android NDK.
# Usage: ANDROID_NDK_HOME=/path/to/android-ndk-r27c scripts/build-native.sh
# (or pass the NDK path as the first argument)
set -euo pipefail

NDK="${1:-${ANDROID_NDK_HOME:-}}"
if [ -z "$NDK" ]; then
  echo "usage: $0 /path/to/android-ndk-r27c   (or set ANDROID_NDK_HOME)" >&2
  exit 1
fi

HOST_TAG="linux-x86_64"
case "$(uname -s)" in
  Darwin) HOST_TAG="darwin-x86_64" ;;
  MINGW*|MSYS*|CYGWIN*) HOST_TAG="windows-x86_64" ;;
esac

CXX="$NDK/toolchains/llvm/prebuilt/$HOST_TAG/bin/aarch64-linux-android35-clang++"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/app/src/main/jniLibs/arm64-v8a/librecentsclear.so"
mkdir -p "$(dirname "$OUT")"

"$CXX" -shared -fPIC -O2 -std=c++20 \
  -fvisibility=hidden -fno-exceptions -fno-rtti \
  -Wall -Wextra -Werror \
  -nostdlib++ -Wl,--as-needed \
  -Wl,-z,max-page-size=16384 -Wl,--gc-sections -Wl,-s \
  -o "$OUT" "$ROOT/app/src/main/cpp/recents_clear.cpp" -llog -ldl

echo "built $OUT"
