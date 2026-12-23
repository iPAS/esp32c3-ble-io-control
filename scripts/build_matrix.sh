#!/usr/bin/env bash
# Build every variant in configs/ into build-<name>/.  Variants whose
# file starts with "# Must FAIL" are negative tests and must not compile.
source "$(dirname "$0")/_common.sh" "$@"
status=0
for f in configs/*.defaults; do
    name=$(basename "$f" .defaults)
    dir="build-$name"
    expect_fail=0
    head -1 "$f" | grep -q '^# Must FAIL' && expect_fail=1
    rm -rf "$dir"
    if idf.py -B "$dir" -D SDKCONFIG="$dir/sdkconfig" \
            -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;$f" build \
            >"$dir.log" 2>&1; then
        built=1
    else
        built=0
    fi
    warnings=$(grep -c 'warning:' "$dir.log" || true)
    if [ $expect_fail = 1 ]; then
        if [ $built = 0 ] && grep -q '#error' "$dir.log"; then
            echo "PASS  $name (rejected as expected: $(grep -o 'error "[^"]*"' "$dir.log" | head -1))"
        else
            echo "FAIL  $name (expected a compile error)"; status=1
        fi
    elif [ $built = 1 ]; then
        size=$(stat -f%z "$dir/esp32c3_ble_oc_controller.bin" 2>/dev/null \
               || stat -c%s "$dir/esp32c3_ble_oc_controller.bin")
        mode=$(grep -E '^CONFIG_ESPTOOLPY_FLASHMODE=' "$dir/sdkconfig")
        echo "PASS  $name ($size bytes, $warnings warnings, $mode)"
    else
        echo "FAIL  $name (see $dir.log)"; status=1
    fi
done
exit $status
