#!/usr/bin/env bash
# Upload the built WUHB package to a Wii U running FTPiiU / FTPiiU Everywhere.
#
# Usage:
#   ./deploy.sh <wiiu-ip> [ftp-port]
#   FTPIIU_HOST=192.168.1.50 FTPIIU_PORT=50000 ./deploy.sh
#
# Optional credentials:
#   FTPIIU_USER (default: anonymous)
#   FTPIIU_PASS (default: anonymous)
#
# The WUHB already contains the game data under /content/wipeout, so only
# WIIUpout.wuhb needs to be transferred. Old saves from /wiiu/apps/wipeout
# are migrated automatically on first launch.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

HOST="${1:-${FTPIIU_HOST:-}}"
PORT="${2:-${FTPIIU_PORT:-50000}}"
FTP_USER="${FTPIIU_USER:-anonymous}"
FTP_PASS="${FTPIIU_PASS:-anonymous}"
LOCAL_FILE="${WUHB_FILE:-WIIUpout.wuhb}"
REMOTE_DIR="/wiiu/apps/WIIUpout"
REMOTE_FILE="$REMOTE_DIR/WIIUpout.wuhb"

if [[ -z "$HOST" ]]; then
    echo "Użycie: $0 <adres-IP-WiiU> [port-FTPiiU] (domyślny port: $PORT)" >&2
    exit 2
fi

if [[ ! -f "$LOCAL_FILE" ]]; then
    echo "Brak $LOCAL_FILE — buduję najpierw przez make..." >&2
    make -j"$(nproc 2>/dev/null || echo 4)"
fi

if ! command -v curl >/dev/null 2>&1; then
    echo "Brak programu curl w PATH." >&2
    exit 1
fi

echo "Wysyłam $LOCAL_FILE -> ftp://$HOST:$PORT$REMOTE_FILE"
curl --fail --show-error --progress-bar \
    --ftp-create-dirs \
    --user "$FTP_USER:$FTP_PASS" \
    --upload-file "$LOCAL_FILE" \
    "ftp://$HOST:$PORT$REMOTE_FILE"

echo "Gotowe. Uruchom WIIUpout z menu Aroma (kanał Wii U Menu / Homebrew Launcher)."
