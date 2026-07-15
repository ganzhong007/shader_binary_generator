#!/usr/bin/env bash
# Build (optional), push to ATK board, run triangle, pull program binary back.
#
# Usage:
#   export BOARD=root@192.168.137.249
#   export SSHPASS='your-password'   # optional; needs sshpass
#   ./fetch_binary.sh
#
# Env:
#   BOARD      ssh target (required), e.g. root@192.168.137.249
#   SSHPASS    password for sshpass (optional)
#   REMOTE_DIR remote work dir (default: /tmp/triangle_gles)
#   SYSROOT    optional sysroot for cross-compile
#   SKIP_BUILD set to 1 to skip local make
#   FRAMES     frames to render on board (default: 90)

set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"

BOARD="${BOARD:-}"
REMOTE_DIR="${REMOTE_DIR:-/tmp/triangle_gles}"
FRAMES="${FRAMES:-90}"
BIN_NAME="triangle_program.bin"
FMT_NAME="triangle_program.format"

# Old OpenSSH on ATK boards often only offers ssh-rsa
SSH_BASE_OPTS=(
  -o HostKeyAlgorithms=+ssh-rsa
  -o PubkeyAcceptedAlgorithms=+ssh-rsa
  -o StrictHostKeyChecking=accept-new
)

SSH=()
SCP=()
if [[ -n "${SSHPASS:-}" ]] && command -v sshpass >/dev/null 2>&1; then
  SSH=(sshpass -e ssh "${SSH_BASE_OPTS[@]}")
  SCP=(sshpass -e scp "${SSH_BASE_OPTS[@]}")
else
  SSH=(ssh "${SSH_BASE_OPTS[@]}")
  SCP=(scp "${SSH_BASE_OPTS[@]}")
fi

if [[ -z "$BOARD" ]]; then
  echo "Set BOARD first, e.g.:"
  echo "  export BOARD=root@192.168.137.249"
  echo "  ./fetch_binary.sh"
  exit 1
fi

if [[ "${SKIP_BUILD:-0}" != "1" ]]; then
  if [[ -n "${SYSROOT:-}" ]]; then
    make SYSROOT="$SYSROOT"
  else
    make
  fi
fi

if [[ ! -x ./triangle ]]; then
  echo "missing ./triangle — build on board or set SYSROOT and rebuild"
  exit 1
fi

echo "==> push to $BOARD:$REMOTE_DIR"
"${SSH[@]}" "$BOARD" "mkdir -p '$REMOTE_DIR'"
"${SCP[@]}" ./triangle "$BOARD:$REMOTE_DIR/triangle"
"${SSH[@]}" "$BOARD" "chmod +x '$REMOTE_DIR/triangle'"

echo "==> run on board (saves $BIN_NAME / $FMT_NAME)"
"${SSH[@]}" -t "$BOARD" "cd '$REMOTE_DIR' && rm -f '$BIN_NAME' '$FMT_NAME' && ./triangle --frames '$FRAMES'"

echo "==> pull binaries into $ROOT"
"${SCP[@]}" "$BOARD:$REMOTE_DIR/$BIN_NAME" "$BOARD:$REMOTE_DIR/$FMT_NAME" "$ROOT/"

ls -l "$ROOT/$BIN_NAME" "$ROOT/$FMT_NAME"
echo "OK: program binary is in $ROOT"
echo "Re-test on board with binary load:"
echo "  ssh ${SSH_BASE_OPTS[*]} $BOARD \"cd $REMOTE_DIR && ./triangle --load --frames 60\""
