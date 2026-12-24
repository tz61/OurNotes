#!/usr/bin/env bash
# Builds the Android app: dist/OurNotes-<version>-android-<abi>.apk
#
#   scripts/build-android.sh [arm64 | x86_64]     (default: arm64; x86_64 is for the emulator)
#
# Needs Qt for Android (QT_ROOT, default ~/Qt/6.11.3, with gcc_64 beside it), the Android SDK
# and NDK (ANDROID_SDK_ROOT, default ~/Android/Sdk) and a JDK 17 or later.
#
# Signed with the key in QT_ANDROID_KEYSTORE_PATH, _ALIAS, _STORE_PASS and _KEY_PASS
# (scripts/android-keystore.sh makes one), otherwise with this computer's debug key: Android
# only updates an installed app from an APK signed with the same key.
set -euo pipefail
cd "$(dirname "$0")/.."

arch="${1:-arm64}"
qt="${QT_ROOT:-$HOME/Qt/6.11.3}"
sdk="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
export ANDROID_SDK_ROOT="$sdk" ANDROID_HOME="$sdk"
ndk="${ANDROID_NDK_ROOT:-$(ls -d "$sdk"/ndk/* | sort -V | tail -n1)}"
export ANDROID_NDK_ROOT="$ndk"
case "$arch" in
    arm64) abi=arm64-v8a kit=android_arm64_v8a ;;
    x86_64) abi=x86_64 kit=android_x86_64 ;;
    *) echo "arm64 or x86_64, not $arch" >&2; exit 1 ;;
esac
scripts/mobile-deps.sh "android-$arch"
deps="$PWD/.deps/mobile/android-$arch"
build="build-android-$arch"
"$qt/$kit/bin/qt-cmake" -S . -B "$build" -DCMAKE_BUILD_TYPE=Release \
    -DQT_HOST_PATH="$qt/gcc_64" -DANDROID_SDK_ROOT="$sdk" -DANDROID_NDK_ROOT="$ndk" \
    -DOURNOTES_BUILD_MOBILE=ON -DOURNOTES_BUILD_GUI=OFF -DOURNOTES_BUILD_CLI=OFF -DOURNOTES_BUILD_SERVER=OFF \
    -DOURNOTES_BUILD_TESTS=OFF -DMUPDF_ROOT="$deps" -DOPENSSL_ROOT_DIR="$deps" -DOPENSSL_USE_STATIC_LIBS=ON \
    -DCMAKE_FIND_ROOT_PATH="$deps" ${OURNOTES_CMAKE_ARGS:-}
cmake --build "$build" --target ournotes_app_prepare_apk_dir -j"$(nproc)"

version="$(sed -n 's/^ *VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt | head -n1)"
out="$PWD/$build/src/mobile/android-build"
mkdir -p dist
apk="dist/OurNotes-$version-android-$arch.apk"
settings="$PWD/$build/src/mobile/android-ournotes_app-deployment-settings.json"
# Gradle gets its parts from the network, which refuses at times (429, too many requests from
# GitHub's machines): again, after a while. What has come already is kept.
package() {
    local wait
    for wait in 45 120 ""; do
        "$qt/gcc_64/bin/androiddeployqt" --input "$settings" --output "$out" --android-platform android-36 --release "$@" && return 0
        [ -n "$wait" ] || return 1
        echo "the package could not be made: again in $wait seconds"
        sleep "$wait"
    done
}
if [ -n "${QT_ANDROID_KEYSTORE_PATH:-}" ]; then
    package --sign
    built="$(ls "$out"/build/outputs/apk/release/*-signed.apk)"
else
    package
    tools="$(ls -d "$sdk"/build-tools/* | sort -V | tail -n1)"
    key="$HOME/.android/debug.keystore"
    [ -f "$key" ] || { mkdir -p "$HOME/.android" && keytool -genkeypair -keystore "$key" -storepass android -keypass android \
        -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US"; }
    built="$out/ournotes.apk"
    "$tools/zipalign" -f -P 16 4 "$(ls "$out"/build/outputs/apk/release/*-unsigned.apk)" "$built"
    "$tools/apksigner" sign --ks "$key" --ks-pass pass:android --key-pass pass:android "$built"
    echo "note: signed with this computer's debug key"
fi
cp "$built" "$apk"
ls -l "$apk"
