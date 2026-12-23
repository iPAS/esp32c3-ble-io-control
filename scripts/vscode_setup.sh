#!/usr/bin/env bash
# Generate .vscode/settings.json (machine-specific, not tracked) pointing
# the Espressif extension at the in-project SDK.  Re-run after moving the
# project or reinstalling the SDK.
source "$(dirname "$0")/_common.sh" "$@"
pyenv=$(ls -d "$IDF_TOOLS_PATH"/python_env/idf*_env | head -1)
cat > .vscode/settings.json <<JSON
{
  "idf.customExtraVars": {
    "IDF_PATH": "$IDF_PATH",
    "IDF_TOOLS_PATH": "$IDF_TOOLS_PATH",
    "IDF_PYTHON_ENV_PATH": "$pyenv"
  },
  "idf.port": "${PORT:-}",
  "idf.flashType": "UART",
  "C_Cpp.default.compileCommands": "\${workspaceFolder}/build/compile_commands.json",
  "files.exclude": { "sdk/.espressif": true }
}
JSON
echo "Wrote .vscode/settings.json (PORT=${PORT:-unset})"
