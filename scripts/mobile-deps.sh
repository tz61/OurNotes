#!/usr/bin/env bash
# Builds MuPDF and OpenSSL, as static libraries, for a phone or tablet: what the mobile app
# (src/mobile) is linked with.
#
#   scripts/mobile-deps.sh android-arm64 | android-x86_64 | ios-arm64 | ios-simulator-x86_64
#
# They go to .deps/mobile/<target>/ (include/, lib/); one that is there already is kept.
# Android needs ANDROID_NDK_ROOT (or the newest NDK in $ANDROID_SDK_ROOT, ~/Android/Sdk);
# iOS needs a Mac with Xcode. (Qt's libraries for the iOS Simulator are for x86_64 only: on a
# Mac with Apple silicon it runs them with Rosetta.)
set -euo pipefail

MUPDF_VERSION=1.28.5
MUPDF_SHA256=98a5c10cda20c3992cdf76ff6b2a1149c32bd79cc796d3f703230b1185b7e934
OPENSSL_VERSION=3.5.10
OPENSSL_SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
ANDROID_API=28
IOS_MIN=17.0

target="${1:?target: android-arm64, android-x86_64, ios-arm64 or ios-simulator-x86_64}"
root="$(cd "$(dirname "$0")/.." && pwd)"
downloads="$root/.deps/mobile/downloads"
prefix="$root/.deps/mobile/$target"
work="$root/.deps/mobile/build-$target"
jobs="$( (nproc || sysctl -n hw.ncpu) 2>/dev/null)"
mkdir -p "$downloads" "$prefix/lib" "$prefix/include" "$work"

fetch() {  # url file sha256
    [ -f "$downloads/$2" ] || curl -fL --retry 3 -o "$downloads/$2" "$1"
    if command -v sha256sum >/dev/null; then echo "$3  $downloads/$2" | sha256sum -c -
    else echo "$3  $downloads/$2" | shasum -a 256 -c -; fi
}

case "$target" in
android-*)
    sdk="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
    export ANDROID_NDK_ROOT="${ANDROID_NDK_ROOT:-$(ls -d "$sdk"/ndk/* | sort -V | tail -n1)}"
    bin="$(echo "$ANDROID_NDK_ROOT"/toolchains/llvm/prebuilt/*/bin)"
    case "$target" in
        android-arm64) triple=aarch64-linux-android ssl=android-arm64 ;;
        android-x86_64) triple=x86_64-linux-android ssl=android-x86_64 ;;
        *) echo "unknown target: $target" >&2; exit 1 ;;
    esac
    CC="$bin/$triple$ANDROID_API-clang" CXX="$bin/$triple$ANDROID_API-clang++"
    AR="$bin/llvm-ar" RANLIB="$bin/llvm-ranlib"
    ssl_args=("$ssl" "-D__ANDROID_API__=$ANDROID_API")
    export PATH="$bin:$PATH"
    os=android
    ;;
ios-*)
    case "$target" in
        ios-arm64) sdk=iphoneos ssl=ios64-xcrun flags="-arch arm64 -miphoneos-version-min=$IOS_MIN" ;;
        ios-simulator-x86_64) sdk=iphonesimulator ssl=iossimulator-x86_64-xcrun
            flags="-arch x86_64 -mios-simulator-version-min=$IOS_MIN" ;;
        *) echo "unknown target: $target" >&2; exit 1 ;;
    esac
    root_sdk="$(xcrun --sdk $sdk --show-sdk-path)"
    CC="$(xcrun --sdk $sdk -f clang) $flags -isysroot $root_sdk"
    CXX="$(xcrun --sdk $sdk -f clang++) $flags -isysroot $root_sdk"
    AR="$(xcrun --sdk $sdk -f ar)" RANLIB="$(xcrun --sdk $sdk -f ranlib)"
    ssl_args=("$ssl" "-mios-version-min=$IOS_MIN")
    [ "$sdk" = iphonesimulator ] && ssl_args=("$ssl" "-mios-simulator-version-min=$IOS_MIN")
    os=ios
    # iOS's SDK has no <sys/random.h>, where MuPDF looks for getentropy() on Apple's systems:
    # one with the system's own secure source in its place
    mkdir -p "$work/compat/sys"
    cat > "$work/compat/sys/random.h" <<'H'
#include <stdlib.h>
static inline int getentropy(void *data, size_t size) { arc4random_buf(data, size); return 0; }
H
    mupdf_flags=" -I$work/compat"
    ;;
*) echo "unknown target: $target" >&2; exit 1 ;;
esac

if [ ! -f "$prefix/lib/libmupdf.a" ]; then
    echo "==> MuPDF $MUPDF_VERSION for $target"
    fetch "https://mupdf.com/downloads/archive/mupdf-$MUPDF_VERSION-source.tar.gz" mupdf.tar.gz "$MUPDF_SHA256"
    rm -rf "$work/mupdf" && mkdir -p "$work/mupdf"
    tar -xzf "$downloads/mupdf.tar.gz" -C "$work/mupdf" --strip-components=1
    # tofu: without the fallback fonts for the world's other scripts, a third of the size;
    # those for Chinese, Japanese and Korean stay
    args=(OS=$os build=release tofu=yes HAVE_X11=no HAVE_GLUT=no HAVE_CURL=no HAVE_LIBCRYPTO=no HAVE_OBJCOPY=no
          mujs=no "XCFLAGS=-fPIC${mupdf_flags:-}" "CC=$CC" "CXX=$CXX" "AR=$AR" "RANLIB=$RANLIB")
    make -C "$work/mupdf" -j"$jobs" "${args[@]}" generate
    make -C "$work/mupdf" -j"$jobs" "${args[@]}" libs
    cp -R "$work/mupdf/include/mupdf" "$prefix/include/"
    find "$work/mupdf/build" -name 'libmupdf-third.a' -exec cp {} "$prefix/lib/" \;
    find "$work/mupdf/build" -name 'libmupdf.a' -exec cp {} "$prefix/lib/" \;
    if [ "$os" = ios ]; then
        # An iOS app is one program with Qt in it, and Qt has a HarfBuzz, FreeType, libjpeg...
        # of its own: with two of them, Qt called MuPDF's HarfBuzz and crashed at its first
        # text. All of MuPDF in one object, with nothing but its own functions to be seen.
        (cd "$prefix/lib"
         xcrun nm -gUm libmupdf.a 2>/dev/null | grep -v "private external" |
             sed -nE 's/.* external (_(fz|pdf)_[A-Za-z0-9_]+)$/\1/p' | sort -u > "$work/exported"
         $CC -nostdlib -Wl,-r -Wl,-exported_symbols_list,"$work/exported" -Wl,-all_load \
             libmupdf.a libmupdf-third.a -o "$work/mupdf.o"
         echo 'extern const int ournotes_no_third; const int ournotes_no_third = 0;' > "$work/none.c"
         $CC -c "$work/none.c" -o "$work/none.o"
         rm libmupdf.a libmupdf-third.a
         "$AR" rcs libmupdf.a "$work/mupdf.o"
         "$AR" rcs libmupdf-third.a "$work/none.o"
         rm "$work"/mupdf.o "$work"/none.[co] "$work/exported")
    fi
    rm -rf "$work/mupdf"
fi

if [ ! -f "$prefix/lib/libssl.a" ]; then
    echo "==> OpenSSL $OPENSSL_VERSION for $target"
    fetch "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz" \
        openssl.tar.gz "$OPENSSL_SHA256"
    rm -rf "$work/openssl" && mkdir -p "$work/openssl"
    tar -xzf "$downloads/openssl.tar.gz" -C "$work/openssl" --strip-components=1
    (cd "$work/openssl"
     unset CC CXX AR RANLIB
     ./Configure "${ssl_args[@]}" no-shared no-tests no-apps no-docs no-engine no-legacy no-module \
         --prefix="$prefix" --libdir=lib
     make -j"$jobs" build_libs
     make install_dev)
    rm -rf "$work/openssl"
fi
rm -rf "$work/compat"
rmdir "$work" 2>/dev/null || true
echo "==> $prefix"
ls -l "$prefix/lib"/*.a
