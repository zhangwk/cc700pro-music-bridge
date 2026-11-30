#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "$0")"
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Library/Android/sdk}}
tools="$sdk/build-tools/35.0.0"
platform="$sdk/platforms/android-35/android.jar"
output="$PWD/out"
apk=${CC700_APK_OUTPUT:-"$output/cc700pro-music-test.apk"}
if [[ ! -x "$tools/aapt2" || ! -f "$platform" ]]; then
    echo '需要 Android SDK Platform 35 和 Build Tools 35.0.0。请设置 ANDROID_HOME。' >&2
    exit 1
fi

mkdir -p "$output"
work=$(mktemp -d "$output/build.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/classes" "$work/dex"

javac --release 8 -encoding UTF-8 -cp "$platform" -d "$work/classes" src/*.java
jar cf "$work/classes.jar" -C "$work/classes" .
"$tools/d8" --lib "$platform" --min-api 28 --output "$work/dex" "$work/classes.jar"
"$tools/aapt2" link -I "$platform" --manifest AndroidManifest.xml -o "$work/unsigned.apk"
zip -jq "$work/unsigned.apk" "$work/dex/classes.dex"
"$tools/zipalign" -f 4 "$work/unsigned.apk" "$work/aligned.apk"

key="$output/debug.keystore"
if [[ ! -f "$key" ]]; then
    keytool -genkeypair -keystore "$key" -storepass android -keypass android \
        -alias androiddebugkey -keyalg RSA -keysize 2048 -validity 10000 \
        -dname 'CN=CC700Pro Music Debug'
fi

"$tools/apksigner" sign --ks "$key" --ks-pass pass:android --key-pass pass:android \
    --v4-signing-enabled false --out "$work/cc700pro-music-test.apk" "$work/aligned.apk"
"$tools/apksigner" verify "$work/cc700pro-music-test.apk"
mv -f "$work/cc700pro-music-test.apk" "$apk"
printf '%s\n' "$apk"
