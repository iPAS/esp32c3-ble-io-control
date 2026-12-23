# shellcheck shell=bash
# Source this file:  source scripts/env.sh
# Activates the in-project ESP-IDF (sdk/esp-idf) and tools (sdk/.espressif)
# without changing the caller's shell options.

if [ -n "${BASH_SOURCE[0]:-}" ]; then
    _oc_env_src="${BASH_SOURCE[0]}"
elif [ -n "${ZSH_VERSION:-}" ]; then
    # shellcheck disable=SC2296
    _oc_env_src="${(%):-%x}"
else
    _oc_env_src="$0"
fi
OC_PROJECT_DIR="$(cd "$(dirname "$_oc_env_src")/.." && pwd)"
unset _oc_env_src
export OC_PROJECT_DIR

export IDF_PATH="$OC_PROJECT_DIR/sdk/esp-idf"
export IDF_TOOLS_PATH="$OC_PROJECT_DIR/sdk/.espressif"
export PIP_CACHE_DIR="$OC_PROJECT_DIR/sdk/.cache/pip"
export IDF_COMPONENT_CACHE_PATH="$OC_PROJECT_DIR/sdk/.cache/components"
# ESP-IDF v6.1 is pinned to Python 3.12 via a shim in sdk/pybin.
case ":$PATH:" in
    *":$OC_PROJECT_DIR/sdk/pybin:"*) ;;
    *) export PATH="$OC_PROJECT_DIR/sdk/pybin:$PATH" ;;
esac

if [ ! -f "$IDF_PATH/export.sh" ]; then
    echo "env.sh: ESP-IDF not found at $IDF_PATH (see docs/setup.md)" >&2
    return 1 2>/dev/null || exit 1
fi

# shellcheck disable=SC1091
. "$IDF_PATH/export.sh" >/dev/null || {
    echo "env.sh: export.sh failed; rerun: $IDF_PATH/install.sh esp32c3" >&2
    return 1 2>/dev/null || exit 1
}

# Serial port: honour PORT if set, else the single CH343 device if exactly one.
if [ -z "${PORT:-}" ]; then
    _oc_ports=$(ls /dev 2>/dev/null \
        | grep -E '^(cu\.usbmodem|cu\.wchusbserial|ttyACM|ttyUSB)' \
        | sed 's|^|/dev/|' || true)
    if [ "$(printf '%s\n' "$_oc_ports" | grep -c .)" = "1" ]; then
        export PORT="$_oc_ports"
    fi
    unset _oc_ports
fi

echo "ESP-IDF $(git -C "$IDF_PATH" describe --tags 2>/dev/null) at $IDF_PATH"
echo "PORT=${PORT:-<unset: set PORT=/dev/cu.… explicitly>}"
