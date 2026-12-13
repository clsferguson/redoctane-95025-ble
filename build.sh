#!/usr/bin/env bash
set -euo pipefail

cd -- "$(dirname -- "$0")"
index_url=https://espressif.github.io/arduino-esp32/package_esp32_index.json
board=esp32:esp32:esp32:FlashSize=4M,FlashMode=dio,PartitionScheme=default
sketch=firmware/RedOctane95025

if [[ "${1:-}" == "--install" ]]; then
  arduino-cli core update-index --additional-urls "$index_url"
  arduino-cli core install esp32:esp32@3.3.13 --additional-urls "$index_url"
  arduino-cli lib install --no-deps 'NimBLE-Arduino@2.6.0' 'ESP32-BLE-Gamepad@0.8.0'
fi

compile_flags=()
if [[ -n "${GUITAR_UPDATE_PASSWORD:-}" ]]; then
  if [[ ! "$GUITAR_UPDATE_PASSWORD" =~ ^[a-zA-Z0-9]{8,63}$ ]]; then
    echo "GUITAR_UPDATE_PASSWORD must contain 8 to 63 letters or digits." >&2
    exit 1
  fi
  compile_flags+=(--build-property "compiler.cpp.extra_flags=-DREDOCTANE_UPDATE_PASSWORD=$GUITAR_UPDATE_PASSWORD")
fi

arduino-cli compile --fqbn "$board" --additional-urls "$index_url" \
  --build-path "$PWD/build" "${compile_flags[@]}" "$sketch"

mkdir -p dist
cp build/RedOctane95025.ino.merged.bin dist/redoctane-95025-usb.bin
cp build/RedOctane95025.ino.bin dist/redoctane-95025-ota.bin
(cd dist && sha256sum redoctane-95025-usb.bin redoctane-95025-ota.bin > SHA256SUMS)
