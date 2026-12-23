# Setup

The SDK and its tools live **inside the project** under `sdk/`, which Git
ignores.
Nothing is installed system-wide.

## Versions in use

| Item | Version |
|---|---|
| Host | macOS 26.3 (25D125), arm64 |
| ESP-IDF | v6.1.1, commit `051e4c4eb20346e043cdd47bc388fde75ff8af63` |
| Toolchain | riscv32-esp-elf-gcc 15.2.0 (crosstool-NG esp-15.2.0_20251204) |
| Python (SDK) | 3.12.14 (Homebrew `python3.12`, via `sdk/pybin` shim) |
| CMake / Ninja | 4.4.3 / 1.13.2 (Homebrew) |
| esptool | 5.7.0 |
| VS Code extension | espressif.esp-idf-extension 2.3.0 |

Python 3.15 is the system default on this Mac.
The SDK is pinned to 3.12 because this ESP-IDF release predates 3.15.

## Install the SDK into the project

```bash
cd /path/to/emu-fire
mkdir -p sdk/pybin
ln -sf "$(command -v python3.12)" sdk/pybin/python3
ln -sf "$(command -v python3.12)" sdk/pybin/python
git clone --depth 1 --branch v6.1.1 --recurse-submodules \
    --shallow-submodules https://github.com/espressif/esp-idf.git sdk/esp-idf
cd sdk/esp-idf
PATH="$PWD/../pybin:$PATH" IDF_TOOLS_PATH="$PWD/../.espressif" \
    ./install.sh esp32c3
cd ../..
source scripts/env.sh
idf.py --version
```

About 0.8 GB for the SDK and 3.5 GB for the tools.
On Ubuntu 24.04 the same commands work, with `python3.12` from apt.

`scripts/env.sh` is safe to source from bash or zsh.
It does not change shell options.
It sets `IDF_PATH`, `IDF_TOOLS_PATH`, pip and component caches under
`sdk/.cache`, and `PORT` when exactly one USB serial device is present.

## Sanity check

```bash
source scripts/env.sh
cp -R "$IDF_PATH/examples/get-started/hello_world" /tmp/hello_world
cd /tmp/hello_world && idf.py set-target esp32c3 && idf.py build
```

## USB serial port

The LuatOS CORE ESP32-C3 has a **WCH CH343** USB-UART bridge:

| Property | Value |
|---|---|
| USB ID | `1a86:55d3` ("USB Single Serial") |
| macOS device | `/dev/cu.usbmodemXXXXXXXXXX1` (Apple CDC driver) |
| Linux device | `/dev/ttyACM0`, stable: `/dev/serial/by-id/usb-1a86_USB_Single_Serial_*` |
| Console | UART0 on GPIO20/21 at 115200 |

The chip's native USB Serial/JTAG (GPIO18/19) is **not** wired to the
connector, so there is no JTAG debugging over USB.
On Linux, add yourself to the `dialout` group if the port is not
accessible.

Identify the port:

```bash
# macOS
ioreg -p IOUSB -l -w0 | grep -E '"USB Product Name"|"idVendor"|"idProduct"'
ls /dev/cu.usbmodem*
# Linux
lsusb | grep 1a86; ls -l /dev/serial/by-id/
```

If more than one board is connected, `PORT` is left unset.
Pass `-p` explicitly to every script.

## VS Code

```bash
code --install-extension espressif.esp-idf-extension
./scripts/vscode_setup.sh     # writes .vscode/settings.json (untracked)
```

`vscode_setup.sh` points `idf.customExtraVars` at the in-project SDK and
sets `idf.port`.
IntelliSense uses `build/compile_commands.json` with the existing
Microsoft C/C++ extension.
No clangd or other language server is added.

`.vscode/tasks.json` provides **OC: Build**, **OC: Flash (safe)**,
**OC: Monitor**, **OC: Flash + Monitor**, **OC: Menuconfig**,
**OC: Clean**, **OC: Build matrix** and **OC: Host tests**.

> [!CAUTION]
> On the development Mac, use the **OC: Flash (safe)** task, not the
> extension's flash button.
> The extension runs `idf.py flash`, which fails on this USB path
> (see troubleshooting.md).

OpenOCD is not configured because the board has no USB-JTAG connection.
