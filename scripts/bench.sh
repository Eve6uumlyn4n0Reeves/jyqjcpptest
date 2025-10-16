#!/usr/bin/env bash
set -euo pipefail

if ! command -v wrk >/dev/null 2>&1; then
  echo "wrk not found. Install wrk or adjust this script for your benchmarking tool." >&2
  exit 1
fi

TARGET_URL="${1:-http://127.0.0.1:8080/}"
THREADS="${THREADS:-8}"
CONNECTIONS="${CONNECTIONS:-10000}"
DURATION="${DURATION:-60s}"

wrk -t"${THREADS}" -c"${CONNECTIONS}" -d"${DURATION}" --latency "${TARGET_URL}"
