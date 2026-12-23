#!/usr/bin/env bash
# Flash (see flash.sh) then open the serial monitor (Ctrl+] to exit).
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
"$here/flash.sh" "$@"
exec "$here/monitor.sh" "$@"
