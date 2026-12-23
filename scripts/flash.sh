#!/usr/bin/env bash
# Flash app, bootloader and partition table (never erases whole flash).
source "$(dirname "$0")/_common.sh" "$@"
require_port
idf.py -p "$PORT" ${ARGS[@]+"${ARGS[@]}"} flash
