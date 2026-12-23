#!/bin/sh
# dist.sh - builds and packages the game for release, into dist/:
#
#   silver-macos-<version>.zip      Silver.app (on a Mac only)
#   silver-linux-<version>.zip      the program and its launcher (Docker)
#   silver-windows-<version>.zip    64 and 32 bit (mingw-w64)
#   silver-win9x-<version>.zip      Windows 95 and 98 (Open Watcom)
#   silver-dos-<version>.zip        MS-DOS (Open Watcom)
#   silver-android-<version>.apk    (Android SDK and NDK)
#   silver-ios-<version>.ipa        not signed (on a Mac with Xcode)
#   silver-vita-<version>.vpk       (VitaSDK)
#   silver-psp-<version>.zip        (pspdev)
#   silver-web-<version>.zip        a static site (Emscripten)
#
# The .ipa and the .vpk come with a -README.txt that says how to install
# them.
#
#   sh platforms/dist.sh platform...
#
# The packages hold the engine only, never game data. It stops at the
# first failure.
set -eu
cd "$(dirname "$0")/.."
VERSION=$(cat VERSION)
ROOT=$(pwd)
mkdir -p dist

# package NAME FOLDER FILE...: zips the files in FOLDER, with the documents.
package() {
    name=$1
    folder=$2
    shift 2
    stage=build/dist/$name
    mkdir -p "$stage/$folder"
    for f in "$@"; do
        cp -R "$f" "$stage/$folder/"
    done
    cp LICENSE CHANGES.md "platforms/$name/README.txt" "$stage/$folder/"
    case $name in
    windows|win9x|dos)
        awk '{ printf "%s\r\n", $0 }' "platforms/$name/README.txt" > "$stage/$folder/README.txt" ;;
    esac
    # -FS: the package as the folder is now, over an earlier one.
    (cd "$stage" && zip -qryX -FS "$ROOT/dist/silver-$name-$VERSION.zip" "$folder")
}

[ $# -gt 0 ] || { sed -n '3,20p' "$0"; exit 2; }
for p in "$@"; do
    case $p in
    macos)
        make app MACOS_ARCHS="arm64 x86_64"
        package macos silver build/macos/Silver.app ;;
    linux)
        make linux
        package linux silver build/linux/silver platforms/linux/silver.sh ;;
    windows)
        make windows windows32
        package windows silver build/windows/silver.exe build/windows/silver-x86.exe ;;
    win9x)
        make win9x
        package win9x silver build/win9x/silver.exe ;;
    dos)
        make dos
        package dos SILVER build/dos/silver.exe build/dos/dos32a.exe ;;
    psp)
        make psp
        package psp SILVER build/psp/SILVER/EBOOT.PBP ;;
    web)
        make web
        package web silver build/web/index.html build/web/silver.js build/web/silver.wasm build/web/icon.png ;;
    android)
        make android
        cp build/android/silver.apk "dist/silver-android-$VERSION.apk" ;;
    ios)
        make ios
        cp build/ios/silver.ipa "dist/silver-ios-$VERSION.ipa"
        cp platforms/ios/README.txt "dist/silver-ios-$VERSION-README.txt" ;;
    vita)
        make vita
        cp build/vita/silver.vpk "dist/silver-vita-$VERSION.vpk"
        sed "s/VERSION/$VERSION/" platforms/vita/README.txt > "dist/silver-vita-$VERSION-README.txt" ;;
    *)
        echo "unknown platform $p" >&2
        exit 2 ;;
    esac
done
ls -la dist
