#!/bin/sh
# Name: Bible Focus
# Author: Kindle Bible Focus
# DontUseFBInk

# Relocate launcher to /var/tmp and cd to / so nothing in the shell holds /mnt/us
# open (prevents script breakage or USBMS unmount races when USB is plugged in).
if [ "$(dirname "$0")" != "/var/tmp" ]; then
    cp -pf "$0" /var/tmp/bible-focus-launcher.sh
    chmod +x /var/tmp/bible-focus-launcher.sh
    exec /var/tmp/bible-focus-launcher.sh "$@"
fi

cd / || exit 1

APP_DIR="/mnt/us/bible-focus"
BIN="$APP_DIR/bible-focus"
DB="$APP_DIR/broadsheet.db"
STATE="$APP_DIR/state.db"
LOG="/tmp/bible-focus.log"
FB_DUMP="/var/tmp/bible-focus-fb.dump"

# Noisy Amazon background services we can safely pause while reading to save RAM & battery
TOGGLED_SERVICES="stored webreader kfxreader kfxview todo tmd rcm archive scanner otav3 otaupd"

VOLUMD_MOUNT_DISABLED=0
VOLUMD_STOPPED_BY_US=0
AWESOME_STOPPED_BY_US=0
PILLOW_DISABLED=0
STOPPED_SERVICES=""
UNLOADED_BLANKET_MODS=""
ORIG_FL=""
APP_PID=""
RESTORED=0

is_proc_stopped() {
    pid="$(pidof "$1" 2>/dev/null | awk '{print $1}')"
    [ -n "$pid" ] && grep -q '^State:[[:space:]]*T' "/proc/$pid/status" 2>/dev/null
}

restore_kindle() {
    [ "$RESTORED" -eq 1 ] && return
    RESTORED=1

    # If the child app is still running, ask it to close SQLite DBs cleanly first
    if [ -n "$APP_PID" ] && kill -0 "$APP_PID" 2>/dev/null; then
        kill -TERM "$APP_PID" 2>/dev/null || true
        w=0
        while kill -0 "$APP_PID" 2>/dev/null && [ "$w" -lt 20 ]; do
            usleep 100000
            w=$((w + 1))
        done
        kill -KILL "$APP_PID" 2>/dev/null || true
        wait "$APP_PID" 2>/dev/null || true
    fi

    rm -f /tmp/bible-focus

    # Restore Amazon screensaver module(s), original frontlight level, and powerd defaults
    lipc-set-prop -i com.lab126.powerd preventScreenSaver 0 2>/dev/null || true
    if [ -n "$ORIG_FL" ]; then
        lipc-set-prop -i com.lab126.powerd flIntensity "$ORIG_FL" 2>/dev/null || true
    fi
    for mod in $UNLOADED_BLANKET_MODS; do
        lipc-set-prop com.lab126.blanket load -s "$mod" 2>/dev/null || true
    done

    # Resume background services we paused
    for job in $STOPPED_SERVICES; do
        initctl start "$job" >/dev/null 2>&1 || true
    done

    # Resume awesome WM and restore pillow/Home instantly (no lab126_gui restart!)
    if [ "$AWESOME_STOPPED_BY_US" -eq 1 ] || is_proc_stopped awesome; then
        killall -CONT awesome 2>/dev/null || true
    fi
    if [ -f "$FB_DUMP" ]; then
        cat "$FB_DUMP" >/dev/fb0 2>/dev/null || true
        rm -f "$FB_DUMP"
    fi
    if [ "$PILLOW_DISABLED" -eq 1 ]; then
        lipc-set-prop com.lab126.pillow disableEnablePillow enable 2>/dev/null || true
    fi
    lipc-set-prop com.lab126.appmgrd start app://com.lab126.booklet.home 2>/dev/null || true

    # Now that SQLite DBs are closed and Kindle UI is already up, re-enable USBMS cleanly
    if [ "$VOLUMD_MOUNT_DISABLED" -eq 1 ]; then
        lipc-set-prop -i com.lab126.volumd disableMounting 0 2>/dev/null || true
        VOLUMD_MOUNT_DISABLED=0
    fi
    if [ "$VOLUMD_STOPPED_BY_US" -eq 1 ]; then
        killall -CONT volumd 2>/dev/null || true
        VOLUMD_STOPPED_BY_US=0
    fi

    rm -f /var/tmp/bible-focus-launcher.sh
}

on_signal() {
    restore_kindle
    exit 0
}

# Install cleanup traps BEFORE modifying any Kindle service state
trap 'restore_kindle' EXIT
trap 'on_signal' INT HUP TERM

# Snapshot original frontlight & loaded Blanket screensaver modules before unloading
ORIG_FL="$(lipc-get-prop com.lab126.powerd flIntensity 2>/dev/null || true)"
LOADED_MODS=" $(lipc-get-prop com.lab126.blanket load -s 2>/dev/null || true) "
for mod in screensaver ad_screensaver; do
    case "$LOADED_MODS" in
        *" $mod "*)
            lipc-set-prop com.lab126.blanket unload -s "$mod" 2>/dev/null || true
            UNLOADED_BLANKET_MODS="$UNLOADED_BLANKET_MODS $mod"
            ;;
    esac
done
lipc-set-prop -i com.lab126.powerd preventScreenSaver 0 2>/dev/null || true

# Inhibit USB Mass Storage mounting while Bible Focus holds /mnt/us SQLite DBs open
# (USB charging still works via powerd; native disableMounting keeps volumd responsive)
if pidof volumd >/dev/null 2>&1 && ! is_proc_stopped volumd; then
    if lipc-set-prop -i com.lab126.volumd disableMounting 1 2>/dev/null; then
        VOLUMD_MOUNT_DISABLED=1
    else
        killall -STOP volumd 2>/dev/null || true
        VOLUMD_STOPPED_BY_US=1
    fi
fi

# Keep lab126_gui running (just like KOReader) so Exit to Kindle is instant (~1s),
# never triggers a Kindle restart progress bar, and powerd deep sleep works natively!
# Disable pillow + SIGSTOP awesome so the Amazon clock/status bar never paints over /dev/fb0.
cat /dev/fb0 >"$FB_DUMP" 2>/dev/null || true
if lipc-set-prop com.lab126.pillow disableEnablePillow disable 2>/dev/null; then
    PILLOW_DISABLED=1
fi
if pidof awesome >/dev/null 2>&1 && ! is_proc_stopped awesome; then
    killall -STOP awesome 2>/dev/null || true
    AWESOME_STOPPED_BY_US=1
fi

# Pause noisy background services to save RAM & battery while reading
for job in $TOGGLED_SERVICES; do
    if initctl status "$job" 2>/dev/null | grep -q "running"; then
        if initctl stop "$job" >/dev/null 2>&1; then
            STOPPED_SERVICES="$STOPPED_SERVICES $job"
        fi
    fi
done

# Run standalone Bible Focus app (copy to /tmp since /mnt/us is vfat/noexec)
cp -f "$BIN" /tmp/bible-focus
chmod +x /tmp/bible-focus
BIBLE_FOCUS_WRAPPER=1 /tmp/bible-focus --db "$DB" --state "$STATE" >"$LOG" 2>&1 &
APP_PID=$!
wait "$APP_PID"
APP_PID=""
