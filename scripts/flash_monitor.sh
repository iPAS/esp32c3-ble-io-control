#!/usr/bin/env bash
source "$(dirname "$0")/_common.sh" "$@"
require_port
idf.py -p "$PORT" ${ARGS[@]+"${ARGS[@]}"} flash monitor
