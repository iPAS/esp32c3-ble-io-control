#!/usr/bin/env bash
# Build the firmware.  Extra args go to idf.py (e.g. -B build-ext).
source "$(dirname "$0")/_common.sh" "$@"
if [ ! -f sdkconfig ]; then
    idf.py set-target esp32c3
fi
idf.py ${ARGS[@]+"${ARGS[@]}"} build
idf.py ${ARGS[@]+"${ARGS[@]}"} size
