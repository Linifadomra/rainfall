#!/bin/sh
# Runs pluviometer.dol in Dolphin's software renderer and prints the frame and display-list data it logs.
set -e
dol="${1:-$(dirname "$0")/build/pluviometer.dol}"
[ -f "$dol" ] || { echo "usage: $0 [pluviometer.dol]" >&2; exit 2; }
user="$(mktemp -d)"
mkdir -p "$user/Config"
cat > "$user/Config/GFX.ini" <<EOF
[Settings]
InternalResolution = 1
[Hacks]
EFBAccessEnable = True
EFBToTextureEnable = False
XFBToTextureEnable = False
EFBEmulateFormatChanges = True
EOF
cat > "$user/Config/Logger.ini" <<EOF
[Options]
WriteToFile = True
Verbosity = 1
[Logs]
OSREPORT = True
EOF
timeout 240 dolphin-emu -b -u "$user" -e "$dol" -v Software >/dev/null 2>&1 || true
pkill -x dolphin-emu 2>/dev/null || true
grep -aE "OSREPORT\]: (F |FEND |D |DEND |FRAMES_DONE)" "$user/Logs/dolphin.log" | sed 's/.*OSREPORT\]: //' | tr -d '\r'
rm -rf "$user"
