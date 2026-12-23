#!/usr/bin/env bash
# Builds the iPhone and iPad app on a Mac with Xcode: dist/OurNotes-<version>-ios-unsigned.ipa
#
#   scripts/build-ios.sh [device|simulator|xcode]
#
# device (the default): not signed. It is installed with a tool that signs it with one's own
#   Apple ID, such as AltStore or Sideloadly.
# simulator: for the Simulator, dist/OurNotes-<version>-ios-simulator.zip. (Qt has it for
#   x86_64 only; with Apple silicon that takes Rosetta and Xcode's universal iOS platform:
#   xcodebuild -downloadPlatform iOS -architectureVariant universal)
# xcode: only makes the Xcode project, signed with one's own team (DEVELOPMENT_TEAM, or
#   chosen in Xcode), to run it on a device of one's own. BUNDLE_ID, if org.ournotes.app
#   cannot be registered with that team.
#
# Needs Qt for iOS (QT_ROOT, default ~/Qt/6.11.3, with macos beside it).
set -euo pipefail
cd "$(dirname "$0")/.."

kind="${1:-device}"
qt="${QT_ROOT:-$HOME/Qt/6.11.3}"
case "$kind" in
    device | xcode) target=ios-arm64 sdk=iphoneos arch=arm64 ;;
    simulator) target=ios-simulator-x86_64 sdk=iphonesimulator arch=x86_64 ;;
    *) echo "device, simulator or xcode, not $kind" >&2; exit 1 ;;
esac
scripts/mobile-deps.sh "$target"
deps="$PWD/.deps/mobile/$target"
build="build-$target"
signing=(-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED=NO)
if [ "$kind" = xcode ]; then
    build="build-ios-xcode"
    signing=(-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGN_STYLE=Automatic
             "-DCMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM=${DEVELOPMENT_TEAM:-}"
             "-DOURNOTES_BUNDLE_ID=${BUNDLE_ID:-org.ournotes.app}")
fi
"$qt/ios/bin/qt-cmake" -S . -B "$build" -G Xcode -DQT_HOST_PATH="$qt/macos" \
    -DCMAKE_OSX_SYSROOT="$sdk" -DCMAKE_OSX_ARCHITECTURES=$arch -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 \
    -DOURNOTES_BUILD_MOBILE=ON -DOURNOTES_BUILD_GUI=OFF -DOURNOTES_BUILD_CLI=OFF -DOURNOTES_BUILD_SERVER=OFF \
    -DOURNOTES_BUILD_TESTS=OFF -DMUPDF_ROOT="$deps" -DOPENSSL_ROOT_DIR="$deps" -DOPENSSL_USE_STATIC_LIBS=ON \
    -DCMAKE_FIND_ROOT_PATH="$deps" \
    "${signing[@]}"
if [ "$kind" = xcode ]; then
    echo "Open it, choose your device and Run: $(ls -d "$PWD/$build"/*.xcodeproj)"
    exit 0
fi
cmake --build "$build" --config Release --target ournotes_app -- -quiet -sdk "$sdk" CODE_SIGNING_ALLOWED=NO

version="$(sed -n 's/^ *VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt | head -n1)"
app="$(find "$build" -type d -name OurNotes.app -path "*Release-$sdk*" | head -n1)"
[ -n "$app" ] || { echo "no OurNotes.app in $build" >&2; exit 1; }
/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$app/Info.plist"
mkdir -p dist
if [ "$kind" = simulator ]; then
    out="$PWD/dist/OurNotes-$version-ios-simulator.zip"
    rm -f "$out"
    ditto -c -k --keepParent "$app" "$out"
else
    out="$PWD/dist/OurNotes-$version-ios-unsigned.ipa"
    rm -rf "$build/ipa" "$out" && mkdir -p "$build/ipa/Payload"
    cp -R "$app" "$build/ipa/Payload/"
    (cd "$build/ipa" && zip -qry "$out" Payload)
fi
ls -l "$out"
