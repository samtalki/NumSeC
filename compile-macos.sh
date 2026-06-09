#!/usr/bin/env bash
set -e

# Build NumSeC on macOS (Apple Silicon). Architecture flags are selected by CMake;
# this script only supplies dependency locations.
#   OpenSSL: Homebrew keg-only openssl@3
#   emp-tool / emp-ot: installed prefix (default ~/.local; override with EMP_PREFIX)
EMP_PREFIX="${EMP_PREFIX:-$HOME/.local}"

mkdir -p build && cd build
cmake .. \
  -DCMAKE_INSTALL_PREFIX=./install \
  -DCMAKE_BUILD_TYPE=Release \
  -DOPENSSL_ROOT_DIR="$(brew --prefix openssl@3)" \
  -DCMAKE_PREFIX_PATH="$(brew --prefix);${EMP_PREFIX}"
cmake --build . --target install --parallel
