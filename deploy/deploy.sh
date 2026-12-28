#!/usr/bin/env bash
set -euo pipefail

KINDLE_HOST="${1:-192.168.6.35}"
KINDLE_PORT="${2:-2222}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

echo "==> Ensuring ARM binary is up to date..."
make -C "$ROOT" arm

echo "==> Creating /mnt/us/bible-focus on Kindle ($KINDLE_HOST:$KINDLE_PORT)..."
ssh -o BatchMode=yes -p "$KINDLE_PORT" "root@$KINDLE_HOST" "mkdir -p /mnt/us/bible-focus"

echo "==> Copying bible-focus binary & launcher scriptlet..."
scp -O -P "$KINDLE_PORT" "$ROOT/bible-focus-arm" "root@$KINDLE_HOST:/mnt/us/bible-focus/bible-focus"
scp -O -P "$KINDLE_PORT" "$ROOT/deploy/BibleFocus.sh" "root@$KINDLE_HOST:/mnt/us/documents/BibleFocus.sh"
scp -O -P "$KINDLE_PORT" "$ROOT/deploy/BibleFocus.sh" "root@$KINDLE_HOST:/mnt/us/bible-focus/launch.sh"

# Copy broadsheet.db only if missing or size differs
LOCAL_SZ=$(stat -c%s "$ROOT/data/broadsheet.db")
REMOTE_SZ=$(ssh -o BatchMode=yes -p "$KINDLE_PORT" "root@$KINDLE_HOST" "stat -c%s /mnt/us/bible-focus/broadsheet.db 2>/dev/null || echo 0")
if [ "$LOCAL_SZ" != "$REMOTE_SZ" ]; then
    echo "==> Transferring broadsheet.db ($(numfmt --to=iec "$LOCAL_SZ"))..."
    scp -O -P "$KINDLE_PORT" "$ROOT/data/broadsheet.db" "root@$KINDLE_HOST:/mnt/us/bible-focus/broadsheet.db"
else
    echo "==> broadsheet.db already up to date on Kindle ($LOCAL_SZ bytes)."
fi

echo "==> Deployment complete!"
