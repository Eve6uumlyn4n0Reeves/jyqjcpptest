#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

WRK_BIN="${WRK_BIN:-wrk}"
TARGET_URL="${1:-http://127.0.0.1:8080/}"

if ! command -v "${WRK_BIN}" >/dev/null 2>&1; then
  echo "Unable to find wrk binary (${WRK_BIN}). Set WRK_BIN or install wrk." >&2
  exit 1
fi

"${WRK_BIN}" -t8 -c10000 -d30s --latency "${TARGET_URL}"
