#!/usr/bin/env bash
# Builds the Android app end to end:  scripts/android/build.sh [debug|release]
# prepare_native.sh builds libmain.so / libSDL3.so / FFmpeg with the NDK and fills the Gradle project, Gradle packs the APK.
# Needs: ANDROID_NDK_HOME, the Android SDK (ANDROID_HOME), JDK 17, cmake, ninja, gradle 8.10+, python3.
set -euo pipefail

variant="${1:-debug}"
root="$(cd "$(dirname "$0")/../.." && pwd)"
bash "$root/launcher/android/prepare_native.sh"
case "$variant" in
  debug) task=assembleDebug; apk=debug/app-debug.apk ;;
  release) task=assembleRelease; apk=release/app-release.apk ;;
  *) echo "usage: build.sh [debug|release]" >&2; exit 2 ;;
esac
gradle --no-daemon -p "$root/launcher/android" "$task"
apk_dir="$root/launcher/android/app/build/outputs/apk"
version="$(python3 - "${apk_dir}/${variant}/output-metadata.json" "${apk##*/}" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as metadata_file:
    metadata = json.load(metadata_file)
(version,) = (
    element["versionName"]
    for element in metadata["elements"]
    if element["outputFile"] == sys.argv[2]
)
print(version)
PY
)"
package="OpenMware-$version-android-arm64-$variant.apk"
mkdir -p "$root/dist"
cp "$apk_dir/$apk" "$root/dist/$package"
echo "wrote dist/$package"
