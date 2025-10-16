#!/usr/bin/env bash
set -euo pipefail

BUILD_DIR="${BUILD_DIR:-build}"
GENERATOR="${GENERATOR:-Ninja}"

cmake -S "$(dirname "$0")/.." -B "${BUILD_DIR}" -G "${GENERATOR}" "$@"
cmake --build "${BUILD_DIR}"
