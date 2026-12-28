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

# Stop Amazon's entire GUI stack (framework, Xorg, awesome clock bar, pillow) cleanly
trap "" TERM
killall -TERM luajit 2>/dev/null || true
initctl stop lab126_gui 2>/dev/null || initctl stop framework 2>/dev/null || true
killall -STOP awesome 2>/dev/null || true
sleep 1
trap - TERM

# Run standalone Bible Focus app (copy to /tmp since /mnt/us is vfat/noexec)
cp -f "$BIN" /tmp/bible-focus
chmod +x /tmp/bible-focus
/tmp/bible-focus --db "$DB" --state "$STATE" >/tmp/bible-focus.log 2>&1

# Clean exit: restore Amazon GUI stack
rm -f /tmp/bible-focus
lipc-set-prop com.lab126.powerd preventScreenSaver 0 2>/dev/null || true
cd / && (initctl start lab126_gui 2>/dev/null || initctl start framework 2>/dev/null || true)
