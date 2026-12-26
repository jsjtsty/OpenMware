#!/usr/bin/env bash
# Builds the Apple launchers end to end:
#   scripts/apple/build.sh macos|ios
# 1. CMake builds libmware (mware.framework), FFmpeg's dylibs, the shaders (.metallib) and, on macOS, the player.
# 2. The results are staged in launcher/apple/Staging/<platform>/.
# 3. XcodeGen generates the Xcode project and xcodebuild builds the SwiftUI app around them.
# 4. dist/ gets a versioned macOS ZIP (ad-hoc signed) or iOS IPA (unsigned).
# Needs: Xcode (with the Metal toolchain), cmake, ninja (macOS), xcodegen (brew install xcodegen).
set -euo pipefail

platform="${1:?usage: build.sh macos|ios}"
root="$(cd "$(dirname "$0")/../.." && pwd)"
apple="$root/launcher/apple"
build="$root/build/apple-$platform"
stage="$apple/Staging/$platform"
derived="$root/build/apple-$platform-xcode"
dist="$root/dist"

# Release packages require compiled shaders. An old library may still be
# present if a previous CMake configuration fell back to MSL sources.
case "$platform" in
  macos) sdk=macosx ;;
  ios) sdk=iphoneos ;;
  *) echo "unknown platform $platform" >&2; exit 2 ;;
esac
xcrun --sdk "$sdk" metal --version >/dev/null
xcrun --sdk "$sdk" --find metallib >/dev/null

case "$platform" in
  macos)
    cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
    cmake --build "$build" --target mware openmware_player
    framework="$build/mware.framework"
    ;;
  ios)
    cmake -S "$root" -B "$build" -G Xcode \
      -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
      -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=16.0
    cmake --build "$build" --config Release --target mware -- \
      CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY=""
    framework="$build/Release-iphoneos/mware.framework"
    ;;
esac

rm -rf "$stage"
mkdir -p "$stage/ffmpeg" "$stage/player" "$stage/shaders" "$stage/licenses"
cp -R "$framework" "$stage/mware.framework"
# FFmpeg's dylibs, by the names they are loaded under (libavcodec.63.dylib, not the unversioned or fully versioned links).
find -E "$build/ffmpeg-install/lib" -maxdepth 1 -regex '.*/lib[a-z]+\.[0-9]+\.dylib' -exec cp -L {} "$stage/ffmpeg/" \;
cp "$build/shaders/shaders.metallib" "$stage/shaders/"
cp "$build"/ffmpeg-install/licenses/* "$stage/licenses/"
cp "$build/licenses/FreeType-FTL.txt" "$stage/licenses/"
cp "$root/docs/third-party.md" "$stage/licenses/THIRD-PARTY.md"
if [ "$platform" = macos ]; then cp "$build/openmware-player" "$stage/player/"; fi

# XcodeGen checks the folders of both targets, even when only one platform is built.
for p in macos ios; do mkdir -p "$apple/Staging/$p"/{ffmpeg,player,shaders,licenses}; done
( cd "$apple" && xcodegen generate )

if [ "$platform" = macos ]; then
  xcodebuild -project "$apple/OpenMware.xcodeproj" -scheme OpenMware-macOS -configuration Release \
    -destination 'platform=macOS' -derivedDataPath "$derived" \
    CODE_SIGNING_ALLOWED=NO ARCHS=arm64 build
  app="$derived/Build/Products/Release/OpenMware.app"
  version="$(plutil -extract CFBundleShortVersionString raw -o - "$app/Contents/Info.plist")"
  package="$dist/OpenMware-$version-macos-arm64.zip"
  codesign --force --deep --sign - "$app"
  mkdir -p "$dist"
  ditto -c -k --norsrc --noextattr --keepParent "$app" "$package"
else
  xcodebuild -project "$apple/OpenMware.xcodeproj" -scheme OpenMware-iOS -configuration Release \
    -destination 'generic/platform=iOS' -derivedDataPath "$derived" \
    CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO CODE_SIGN_IDENTITY="" ARCHS=arm64 build
  app="$derived/Build/Products/Release-iphoneos/OpenMware.app"
  version="$(plutil -extract CFBundleShortVersionString raw -o - "$app/Info.plist")"
  package="$dist/OpenMware-$version-ios-arm64-unsigned.ipa"
  mkdir -p "$dist"
  staging="$(mktemp -d "$dist/.ios-package.XXXXXX")"
  trap 'rm -rf "$staging"' EXIT
  mkdir "$staging/Payload"
  cp -R "$app" "$staging/Payload/"
  ( cd "$staging" && zip -qry OpenMware.ipa Payload )
  mv "$staging/OpenMware.ipa" "$package"
fi
echo "wrote $package"
