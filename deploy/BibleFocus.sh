#!/bin/sh
# Name: Bible Focus
# Author: Kindle Bible Focus
# DontUseFBInk

APP_DIR="/mnt/us/bible-focus"
BIN="$APP_DIR/bible-focus"
DB="$APP_DIR/broadsheet.db"
STATE="$APP_DIR/state.db"

# Prevent Kindle screensaver from clobbering /dev/fb0 while running
lipc-set-prop com.lab126.powerd preventScreenSaver 1 2>/dev/null || true

# Stop Amazon's Java framework & any running KOReader so we own /dev/fb0 and touch cleanly
killall -TERM luajit 2>/dev/null || true
initctl stop framework 2>/dev/null || true
sleep 1

# Run standalone Bible Focus app (note: /mnt/us is vfat/noexec, so copy binary to /tmp if needed)
cp -f "$BIN" /tmp/bible-focus
chmod +x /tmp/bible-focus
/tmp/bible-focus --db "$DB" --state "$STATE" >/tmp/bible-focus.log 2>&1

# Clean exit: restore Amazon framework
rm -f /tmp/bible-focus
lipc-set-prop com.lab126.powerd preventScreenSaver 0 2>/dev/null || true
initctl start framework 2>/dev/null || true
