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
KAF_FIFO="/tmp/bible-focus-kaf.fifo"

VOLUMD_MOUNT_DISABLED=0
VOLUMD_STOPPED_BY_US=0
AWESOME_STOPPED_BY_US=0
GUI_STOPPED_BY_US=0
UNLOADED_BLANKET_MODS=""
ORIG_FL=""
APP_PID=""
KAF_PID=""
KAF_FD_OPEN=0
RESTORED=0

is_proc_stopped() {
    pid="$(pidof "$1" 2>/dev/null | awk '{print $1}')"
    [ -n "$pid" ] && grep -q '^State:[[:space:]]*T' "/proc/$pid/status" 2>/dev/null
}

start_kaf_stub() {
    # When lab126_gui is stopped, com.lab126.kaf disappears and powerd assumes
    # boot splash is still active ("Splash screen is on. Ignoring power button"),
    # refusing to enter Screen Saver / Suspended (mem). Publish frameworkStarted=1
    # via stock Kindle Lua + liblipclua so powerd enters true deep sleep (~1-2 mA).
    [ -x /usr/bin/lua ] || return 0
    rm -f "$KAF_FIFO"
    mkfifo "$KAF_FIFO" 2>/dev/null || return 0
    /usr/bin/lua -e '
package.cpath = "/usr/lib/lua/?.so;" .. package.cpath
local ok, lipc = pcall(require, "liblipclua")
if not ok then os.exit(1) end
local h = lipc.init("com.lab126.kaf")
if not h then os.exit(1) end
local p = h:register_int_property("frameworkStarted", "r")
p.value = 1
io.read("*a")
' <"$KAF_FIFO" >/dev/null 2>&1 &
    KAF_PID=$!
    exec 3>"$KAF_FIFO"
    KAF_FD_OPEN=1
}

stop_kaf_stub() {
    if [ "$KAF_FD_OPEN" -eq 1 ]; then
        exec 3>&- 2>/dev/null || true
        KAF_FD_OPEN=0
    fi
    if [ -n "$KAF_PID" ]; then
        kill "$KAF_PID" 2>/dev/null || true
        wait "$KAF_PID" 2>/dev/null || true
        KAF_PID=""
    fi
    rm -f "$KAF_FIFO"
}

release_usbms_protection() {
    if [ "$VOLUMD_MOUNT_DISABLED" -eq 1 ]; then
        lipc-set-prop -i com.lab126.volumd disableMounting 0 2>/dev/null || true
        VOLUMD_MOUNT_DISABLED=0
    fi
    if [ "$VOLUMD_STOPPED_BY_US" -eq 1 ]; then
        killall -CONT volumd 2>/dev/null || true
        VOLUMD_STOPPED_BY_US=0
    fi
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

    # Release com.lab126.kaf BEFORE starting lab126_gui so real framework claims it cleanly
    stop_kaf_stub

    rm -f /tmp/bible-focus

    # Restore Amazon screensaver module(s), original frontlight level, and powerd defaults
    lipc-set-prop -i com.lab126.powerd preventScreenSaver 0 2>/dev/null || true
    if [ -n "$ORIG_FL" ]; then
        lipc-set-prop -i com.lab126.powerd flIntensity "$ORIG_FL" 2>/dev/null || true
    fi
    for mod in $UNLOADED_BLANKET_MODS; do
        lipc-set-prop com.lab126.blanket load -s "$mod" 2>/dev/null || true
    done

    # Always resume awesome WM BEFORE starting lab126_gui so X11/pillow don't hang
    if [ "$AWESOME_STOPPED_BY_US" -eq 1 ] || is_proc_stopped awesome; then
        killall -CONT awesome 2>/dev/null || true
    fi

    # Start Amazon GUI stack while USBMS mounting is still disabled so /mnt/us cannot
    # be unmounted out from under booting framework (which causes framework crash/reboot)
    if [ "$GUI_STOPPED_BY_US" -eq 1 ]; then
        if ! (cd / && (initctl start lab126_gui 2>/dev/null || initctl start framework 2>/dev/null)); then
            echo "BibleFocus.sh: initial lab126_gui start failed, retrying..." >>"$LOG" 2>&1
            sleep 1
            if ! (cd / && (initctl start lab126_gui 2>/dev/null || initctl start framework 2>/dev/null)); then
                echo "BibleFocus.sh: ERROR: failed to restart lab126_gui/framework" >>"$LOG" 2>&1
            fi
        fi

        if [ "$VOLUMD_MOUNT_DISABLED" -eq 1 ] || [ "$VOLUMD_STOPPED_BY_US" -eq 1 ]; then
            # Wait up to 90s for official frameworkStarted=1 and pillow before re-enabling USBMS
            i=0
            ready=0
            while [ "$i" -lt 180 ]; do
                fs="$(lipc-get-prop com.lab126.kaf frameworkStarted 2>/dev/null)"
                pubs="$(lipc-probe -l 2>/dev/null)"
                if [ "$fs" = "1" ] && echo "$pubs" | grep -q '^com\.lab126\.pillow$'; then
                    ready=1
                    break
                fi
                usleep 500000
                i=$((i + 1))
            done
            if [ "$ready" -eq 1 ]; then
                sleep 2
            else
                echo "BibleFocus.sh: WARNING: timed out waiting for frameworkStarted before re-enabling USBMS" >>"$LOG" 2>&1
            fi
            release_usbms_protection
        fi
    else
        release_usbms_protection
    fi

    rm -f /var/tmp/bible-focus-launcher.sh
}

on_signal() {
    restore_kindle
    exit 0
}

# Install cleanup traps BEFORE modifying any Kindle service state
trap 'restore_kindle' EXIT
trap 'on_signal' INT HUP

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
case "$LOADED_MODS" in
    *" splash "*)
        lipc-set-prop com.lab126.blanket unload -s splash 2>/dev/null || true
        ;;
esac
lipc-set-prop -i com.lab126.powerd preventScreenSaver 0 2>/dev/null || true

# Inhibit USB Mass Storage mounting while Bible Focus holds /mnt/us SQLite DBs open
# (USB charging still works via powerd). Prefer volumd's native disableMounting LIPC
# property so volumd stays responsive to contentpackd/cvm on exit; fall back to SIGSTOP.
if pidof volumd >/dev/null 2>&1 && ! is_proc_stopped volumd; then
    if lipc-set-prop -i com.lab126.volumd disableMounting 1 2>/dev/null; then
        VOLUMD_MOUNT_DISABLED=1
    else
        killall -STOP volumd 2>/dev/null || true
        VOLUMD_STOPPED_BY_US=1
    fi
fi

# Stop Amazon's entire GUI stack cleanly (ignore SIGTERM sent by stopping our parent launcher)
trap "" TERM
killall -TERM luajit 2>/dev/null || true
if initctl stop lab126_gui 2>/dev/null || initctl stop framework 2>/dev/null; then
    GUI_STOPPED_BY_US=1
else
    # Even if already stopped, we still want to bring GUI back on Exit to Kindle
    GUI_STOPPED_BY_US=1
fi
if pidof awesome >/dev/null 2>&1 && ! is_proc_stopped awesome; then
    killall -STOP awesome 2>/dev/null || true
    AWESOME_STOPPED_BY_US=1
fi
sleep 1
trap 'on_signal' INT HUP TERM

# Publish com.lab126.kaf frameworkStarted=1 so powerd allows true deep sleep
start_kaf_stub

# Run standalone Bible Focus app (copy to /tmp since /mnt/us is vfat/noexec)
cp -f "$BIN" /tmp/bible-focus
chmod +x /tmp/bible-focus
BIBLE_FOCUS_WRAPPER=1 /tmp/bible-focus --db "$DB" --state "$STATE" >"$LOG" 2>&1 &
APP_PID=$!
wait "$APP_PID"
APP_PID=""
