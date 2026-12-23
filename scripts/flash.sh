#!/usr/bin/env bash
# Flash bootloader, partition table and app (never erases whole flash).
#
# On macOS the default path uses the ROM loader with 256-byte packets
# (see docs/troubleshooting.md: CH343 packet corruption).  Set
# OC_SAFE_FLASH=0 to use plain `idf.py flash` instead.
source "$(dirname "$0")/_common.sh" "$@"
require_port
if [ ! -f build/flash_args ]; then
    echo "No build/flash_args; run scripts/build.sh first" >&2
    exit 2
fi
default_safe=0
[ "$(uname -s)" = "Darwin" ] && default_safe=1
if [ "${OC_SAFE_FLASH:-$default_safe}" = "1" ]; then
    cd build
    python "$SCRIPT_DIR/esptool_small_blocks.py" --chip esp32c3 \
        -p "$PORT" -b "${OC_FLASH_BAUD:-460800}" \
        --before default-reset --after hard-reset --no-stub \
        write-flash @flash_args
else
    idf.py -p "$PORT" ${ARGS[@]+"${ARGS[@]}"} flash
fi
