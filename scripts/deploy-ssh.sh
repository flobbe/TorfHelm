#!/usr/bin/env bash
# Uploads the web app (including webapp/firmware/) to the all-inkl webspace via SSH/rsync.
#
# Configuration in deploy.env next to this repository's root (not in git):
#   DEPLOY_SSH=ssh-w0123456@w0123456.kasserver.com   # SSH login from the KAS
#   DEPLOY_SSH_DIR=/www/htdocs/w0123456/helme        # absolute target folder on the server
# Login with an SSH key (once: ssh-copy-id "$DEPLOY_SSH"), otherwise ssh asks for the password.
#
# Usage: scripts/deploy-ssh.sh [--build] [--dry-run]
#   --build    builds the firmware first, so webapp/firmware/ is up to date
#   --dry-run  only lists what would be uploaded or deleted
#
# Files in the target folder that no longer exist in webapp/ are deleted (rsync --delete).
# For deployment via FTPS see scripts/deploy-lftp.sh.
set -euo pipefail

BUILD=0
DRY_RUN=()
for arg in "$@"; do
  case "$arg" in
    --build) BUILD=1 ;;
    --dry-run) DRY_RUN=(--dry-run) ;;
    *) echo "Unknown option: $arg" >&2; exit 1 ;;
  esac
done

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CONFIG="$ROOT/deploy.env"
[[ -f "$CONFIG" ]] || { echo "Missing $CONFIG (see header of this script)" >&2; exit 1; }
# shellcheck source=/dev/null
source "$CONFIG"
: "${DEPLOY_SSH:?}" "${DEPLOY_SSH_DIR:?}"
command -v rsync >/dev/null || { echo "rsync is not installed (apt install rsync)" >&2; exit 1; }

# Guard for rsync --delete: an absolute path at least two levels deep, never a bare "/" or "/www".
TARGET="${DEPLOY_SSH_DIR%/}"
if [[ "$TARGET" != /* || "$(tr -cd '/' <<<"$TARGET" | wc -c)" -lt 2 ]]; then
  echo "DEPLOY_SSH_DIR must be an absolute folder like /www/htdocs/w0123456/helme" >&2
  exit 1
fi

# Second guard: only write into a new or empty folder, or one that already holds this app.
# rsync creates the folder itself if its parent exists.
# shellcheck disable=SC2029  # $TARGET is meant to be expanded locally
ssh "$DEPLOY_SSH" "[ ! -e '$TARGET' ] || [ -z \"\$(ls -A '$TARGET')\" ] || [ -f '$TARGET/sw.js' ]" || {
  echo "$TARGET on the server is neither empty nor contains sw.js. Aborted, so rsync --delete" >&2
  echo "cannot remove unrelated files. Check DEPLOY_SSH_DIR." >&2
  exit 1
}

if (( BUILD )); then
  pio run -d "$ROOT"
fi

# Changes the service worker cache name so all clients pick up the new files.
STAMP="$(date +%Y%m%d%H%M%S)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cp -r "$ROOT/webapp/." "$TMP/"
sed -i "s/const CACHE = 'helme-v1';/const CACHE = 'helme-$STAMP';/" "$TMP/sw.js"

# -rlz instead of -a: no owner, group or times from the NAS; --checksum finds changed files.
# --chmod: files on the NAS are 0600, which the web server cannot read.
rsync -rlz --checksum --delete --verbose "${DRY_RUN[@]}" \
  --chmod=D755,F644 \
  --exclude .DS_Store \
  "$TMP/" "$DEPLOY_SSH:$TARGET/"

if (( ${#DRY_RUN[@]} )); then
  echo "Dry run only, nothing was changed."
else
  echo "Deployed to $DEPLOY_SSH:$TARGET/ (version $STAMP)"
fi
