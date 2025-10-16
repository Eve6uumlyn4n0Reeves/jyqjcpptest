#!/usr/bin/env bash
set -euo pipefail

BUILD_DIR="${BUILD_DIR:-build}"
BIN_PATH="${BIN_PATH:-${BUILD_DIR}/cxx-http-server}"

if [[ ! -x "${BIN_PATH}" ]]; then
  echo "Binary not found at ${BIN_PATH}. Build the project first." >&2
  exit 1
fi

exec "${BIN_PATH}" "$@"
