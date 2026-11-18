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
log="$user/Logs/dolphin.log"
dolphin-emu -b -u "$user" -e "$dol" -v Software >/dev/null 2>&1 &
pid=$!
limit="${GXT_DOLPHIN_TIMEOUT:-120}"
stall="${GXT_DOLPHIN_STALL:-20}"
waited=0
quiet=0
last=-1
while kill -0 "$pid" 2>/dev/null; do
    sleep 0.5
    waited=$((waited + 1))
    size=$(wc -c < "$log" 2>/dev/null || echo 0)
    if [ "$size" != "$last" ]; then
        last="$size"
        quiet=0
    else
        quiet=$((quiet + 1))
    fi
    if grep -aq "FRAMES_DONE" "$log" 2>/dev/null; then
        break
    fi
    if [ "$quiet" -ge $((stall * 2)) ]; then
        echo "dolphin stalled after: $(grep -aE 'OSREPORT\]: F ' "$log" | sed 's/.*OSREPORT\]: //' | awk '{n=$2} END{print n}')" >&2
        break
    fi
    if [ "$waited" -ge $((limit * 2)) ]; then
        echo "dolphin timed out" >&2
        break
    fi
done
kill "$pid" 2>/dev/null || true
pkill -x dolphin-emu 2>/dev/null || true
grep -aE "OSREPORT\]: (F |FEND |D |DEND |FRAMES_DONE)" "$user/Logs/dolphin.log" | sed 's/.*OSREPORT\]: //' | tr -d '\r'
rm -rf "$user"
