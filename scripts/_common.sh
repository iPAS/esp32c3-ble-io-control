# shellcheck shell=bash
# Shared prologue for the executable scripts (not for interactive use).
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=env.sh
set +u
source "$SCRIPT_DIR/env.sh" >/dev/null 2>&1 || {
    echo "scripts: sourcing env.sh failed; run: source scripts/env.sh" >&2
    exit 1
}
set -u
cd "$OC_PROJECT_DIR"

# Parse "-p PORT" / "--port PORT"; remaining args land in ARGS.
ARGS=()
while [ $# -gt 0 ]; do
    case "$1" in
        -p|--port) PORT="$2"; shift 2 ;;
        *) ARGS+=("$1"); shift ;;
    esac
done
require_port() {
    if [ -z "${PORT:-}" ] || [ ! -e "$PORT" ]; then
        echo "Serial port not set or missing. Use -p /dev/cu.usbmodemXXXX" >&2
        exit 2
    fi
    echo "Using PORT=$PORT"
}
