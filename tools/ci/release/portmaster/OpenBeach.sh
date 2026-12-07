#!/bin/bash
# OpenBeach on PortMaster (docs/build/portmaster.md). It imports the data that ExportForAndroid.cmd or export-android.sh packed on
# the PC, or converts an .iso on the device, then starts the game fullscreen on the port's userdata/ without the desktop settings
# window.

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

source $controlfolder/control.txt
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/openbeach"
BINARY="openbeach.${DEVICE_ARCH:-aarch64}"
USERDATA="$GAMEDIR/userdata"
ZIP="$GAMEDIR/openbeach-data.zip"

cd "$GAMEDIR" || exit 1
> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

data_ready() {
    [ -f "$USERDATA/packs/base/pack.json" ]
}

# The zip holds the PC's game directory itself (packs/, remaster/, SaveGames/, the INIs), the same one Android imports.
import_zip() {
    local tmp="$GAMEDIR/.import" code=0
    pm_message "Importing openbeach-data.zip, this takes a minute..."
    rm -rf "$tmp"
    mkdir -p "$tmp" || return 1
    if command -v unzip >/dev/null 2>&1; then
        unzip -q -o "$ZIP" -d "$tmp" || code=$?
    else
        "$controlfolder/7zzs.${DEVICE_ARCH}" x -y "-o$tmp" "$ZIP" >/dev/null || code=$?
    fi
    if [ $code -ne 0 ]; then
        rm -rf "$tmp"
        pm_message "Cannot unpack openbeach-data.zip. Copy it again and check its size and the free space on the SD card."
        return 1
    fi
    if [ ! -f "$tmp/packs/base/pack.json" ]; then
        rm -rf "$tmp"
        pm_message "openbeach-data.zip has no packs/base/pack.json. Pack userdata/ on the PC with ExportForAndroid.cmd or export-android.sh."
        return 1
    fi
    mkdir -p "$USERDATA"
    # Saves already on the device win over the ones in the zip.
    if [ -d "$USERDATA/SaveGames" ]; then rm -rf "$tmp/SaveGames"; fi
    if ! cp -R "$tmp/." "$USERDATA/"; then
        rm -rf "$tmp"
        pm_message "Cannot copy the imported data to userdata/. Check the free space on the SD card."
        return 1
    fi
    rm -rf "$tmp"
    mv "$ZIP" "$ZIP.imported"
    pm_message "Game data imported. The zip is kept as openbeach-data.zip.imported."
}

# Best effort without a PC: mount the disc image, convert it into a new pack and read the cursors. A CD names no language, so the
# converter may refuse; the PC's openbeach-data.zip is the reliable path.
convert_iso() {
    local iso="" mnt="$GAMEDIR/.iso" code=0
    for candidate in "$GAMEDIR"/*.iso; do
        if [ -f "$candidate" ]; then iso="$candidate"; break; fi
    done
    [ -n "$iso" ] || return 1
    pm_message "Converting $(basename "$iso") on the device. This takes about 15 minutes; keep the device on power."
    mkdir -p "$mnt" || return 1
    if ! $ESUDO mount -o loop,ro "$iso" "$mnt"; then
        $ESUDO rmdir "$mnt" 2>/dev/null
        pm_message "Cannot open the disc image. Copy openbeach-data.zip from the PC instead."
        return 1
    fi
    mkdir -p "$USERDATA/remaster"
    rm -rf "$USERDATA/packs/base.new"
    "$GAMEDIR/obl-convert.${DEVICE_ARCH}" import "$mnt" "$USERDATA/packs/base.new"
    code=$?
    if [ $code -eq 0 ]; then
        "$GAMEDIR/obl-convert.${DEVICE_ARCH}" resources "$mnt" "$USERDATA/remaster"
    fi
    $ESUDO umount "$mnt"
    rmdir "$mnt" 2>/dev/null
    if [ $code -ne 0 ] || [ ! -f "$USERDATA/packs/base.new/pack.json" ]; then
        rm -rf "$USERDATA/packs/base.new"
        pm_message "The conversion failed. Copy openbeach-data.zip from the PC instead; the log has the converter's message."
        return 1
    fi
    rm -rf "$USERDATA/packs/base"
    mv "$USERDATA/packs/base.new" "$USERDATA/packs/base"
}

if ! data_ready; then
    if [ -f "$ZIP" ]; then
        import_zip
    else
        convert_iso
    fi
fi

if ! data_ready; then
    pm_message "No game data yet. On a PC, import your copy of Beach Life, run ExportForAndroid.cmd or export-android.sh, copy openbeach-data.zip into the openbeach port folder, then start the port again."
    exit 1
fi

# The desktop settings window is skipped and the game fills the display; the game resolution is under Options > Video.
export OBL_WINDOWED=0

$ESUDO chmod +x "$GAMEDIR/$BINARY"
$GPTOKEYB "$BINARY" -c "$GAMEDIR/openbeach.gptokeyb" &
pm_platform_helper "$GAMEDIR/$BINARY"
./"$BINARY" --game-dir "$USERDATA" --no-settings

pm_finish
