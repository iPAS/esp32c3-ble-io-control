#!/usr/bin/env bash
# Remove build products (keeps sdkconfig).  Use --full to also drop sdkconfig.
source "$(dirname "$0")/_common.sh" "$@"
idf.py fullclean
rm -rf build-* test/host/build
if [ "${ARGS[0]:-}" = "--full" ]; then rm -f sdkconfig sdkconfig.old; fi
