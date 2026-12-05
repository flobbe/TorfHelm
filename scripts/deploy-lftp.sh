#!/usr/bin/env bash
# Uploads the web app (including webapp/firmware/) to the all-inkl webspace via FTPS.
#
# Configuration in deploy.env next to this repository's root (not in git):
#   DEPLOY_HOST=w0123456.kasserver.com
#   DEPLOY_USER=w0123456
#   DEPLOY_DIR=/helme            # target folder on the webspace
#   DEPLOY_PASS=secret           # FTP password
# The password is passed to lftp via the environment, so it does not show up in
# the process list. Quote it in deploy.env if it contains spaces or $ ('...').
#
# Usage: scripts/deploy-lftp.sh [--build]
# For deployment via SSH/rsync see scripts/deploy-ssh.sh.
#   --build  builds the firmware first, so webapp/firmware/ is up to date
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CONFIG="$ROOT/deploy.env"
[[ -f "$CONFIG" ]] || { echo "Missing $CONFIG (see header of this script)" >&2; exit 1; }
# shellcheck source=/dev/null
source "$CONFIG"
: "${DEPLOY_HOST:?}" "${DEPLOY_USER:?}" "${DEPLOY_DIR:?}" "${DEPLOY_PASS:?}"
command -v lftp >/dev/null || { echo "lftp is not installed (apt install lftp)" >&2; exit 1; }

if [[ "${1:-}" == "--build" ]]; then
  pio run -d "$ROOT"
fi

# Changes the service worker cache name so all clients pick up the new files.
STAMP="$(date +%Y%m%d%H%M%S)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cp -r "$ROOT/webapp/." "$TMP/"
# mirror copies the local permissions. Files on the NAS are 0600, which the web server
# cannot read ("Server unable to read htaccess file"). Use 0644 / 0755 instead.
chmod -R u=rwX,go=rX "$TMP"
sed -i "s/const CACHE = 'helme-v1';/const CACHE = 'helme-$STAMP';/" "$TMP/sw.js"

LFTP_PASSWORD="$DEPLOY_PASS" lftp --env-password -u "$DEPLOY_USER" "$DEPLOY_HOST" <<LFTP
set ftp:ssl-force true
set ftp:ssl-protect-data true
set ssl:verify-certificate yes
mirror --reverse --verbose --exclude-glob .DS_Store "$TMP/" "$DEPLOY_DIR/"
bye
LFTP
echo "Deployed to https://<your domain>${DEPLOY_DIR}/ (version $STAMP)"
