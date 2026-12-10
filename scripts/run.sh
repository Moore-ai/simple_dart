#!/usr/bin/env bash
set -euo pipefail

DART_ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"

# 目标 NUC 上的 OpenVINO 可以安装在独立目录中。
DART_OV_ROOT="${DART_OPENVINO_ROOT:-/usr/local}"
DART_OV_LIB="${DART_OV_ROOT}/runtime/lib/intel64"
if [[ ! -d "$DART_OV_LIB" ]]; then
    DART_OV_LIB="${DART_OV_ROOT}/runtime/lib/aarch64"
fi
export LD_LIBRARY_PATH="${DART_ROOT}/lib:${DART_OV_LIB}:${LD_LIBRARY_PATH:-}"

DART_BIN="${DART_ROOT}/bin/simple_dart"
if [[ ! -x "$DART_BIN" ]]; then
    DART_BIN="${DART_ROOT}/build/bin/simple_dart"
fi

exec "$DART_BIN" --config "${DART_ROOT}/configs/default.yaml" "$@"
