#!/bin/sh
# ROLL on the stock TrimUI system (Brick Pro). Its log stays in this folder.
DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$DIR" || exit 1
export LD_LIBRARY_PATH="$DIR/lib:/usr/trimui/lib:/usr/lib:$LD_LIBRARY_PATH"
export HOME="$DIR"
chmod +x ./roll 2>/dev/null
# A note of what the Brick sees, for when the MicroFreak doesn't show up.
{
    echo "=== ROLL launch $(date)"
    uname -a
    echo "--- sound cards"; cat /proc/asound/cards 2>&1
    echo "--- /dev/snd"; ls /dev/snd 2>&1
    echo "--- usb"; for d in /sys/bus/usb/devices/*; do [ -f "$d/product" ] && echo "$(basename $d): $(cat $d/product)"; done
    echo "--- midi in the kernel"; grep -i "midi\|snd_usb\|snd_rawmidi" /proc/modules 2>&1 | head -5
} > launch-log.txt 2>&1
./roll >> launch-log.txt 2>&1
sync
