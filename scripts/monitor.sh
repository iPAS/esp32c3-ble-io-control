#!/usr/bin/env bash
# Serial monitor (Ctrl+] to exit).
source "$(dirname "$0")/_common.sh" "$@"
require_port
idf.py -p "$PORT" ${ARGS[@]+"${ARGS[@]}"} monitor
