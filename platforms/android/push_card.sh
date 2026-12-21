#!/bin/sh
# Copy the game's folder into the app's folder on an SD card:
#
#   platforms/android/push_card.sh [data] [card]
#
# Android 11 and later keep adb out of Android/data/ on removable storage,
# so each file is streamed in as the app (run-as), which needs an APK
# built with ANDROID_DEBUGGABLE=1. card is the volume under /storage (the
# first one that is not the device's own storage by default). Files whose
# size already matches are skipped. ADB_SERIAL picks a device.
set -eu

SRC=${1:-data}
PKG=io.github.xesf.silver
ADB="adb${ADB_SERIAL:+ -s $ADB_SERIAL}"
CARD=${2:-$($ADB shell ls /storage | tr -d '\r' | grep -v -e '^emulated$' -e '^self$' | head -n 1)}
if [ -z "$CARD" ]; then
    echo "no SD card under /storage" >&2
    exit 1
fi
DEST=/storage/$CARD/Android/data/$PKG/files
if ! $ADB shell run-as $PKG true >/dev/null 2>&1; then
    echo "the installed APK is not debuggable: build it with ANDROID_DEBUGGABLE=1" >&2
    exit 1
fi
echo "to $DEST"
cd "$SRC"
find . -type f ! -name '.DS_Store' | sed 's|^\./||' | sort | while read -r f; do
    size=$(wc -c < "$f" | tr -d ' ')
    have=$($ADB shell "run-as $PKG stat -c %s '$DEST/$f'" </dev/null 2>/dev/null | tr -d '\r' || true)
    if [ "$have" = "$size" ]; then
        continue
    fi
    $ADB shell "run-as $PKG mkdir -p '$DEST/$(dirname "$f")'" </dev/null
    echo "$f ($size bytes)"
    # adb shell passes stdin through (exec-in loses it under run-as).
    $ADB shell "run-as $PKG sh -c 'cat > \"$DEST/$f\"'" < "$f"
done
