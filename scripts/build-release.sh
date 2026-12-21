#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

release_tag=${1:-}
if [[ ! $release_tag =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    printf '%s\n' 'Usage: bash scripts/build-release.sh vMAJOR.MINOR.PATCH' >&2
    exit 1
fi
: "${PICO_SDK_PATH:?Set PICO_SDK_PATH to a Pico SDK checkout with TinyUSB initialized}"

usb_vid=${CAPTAIN_USB_VID:-}
usb_pid=${CAPTAIN_USB_PID:-}
if [[ ! $usb_vid =~ ^0[xX][[:xdigit:]]{4}$ || ! $usb_pid =~ ^0[xX][[:xdigit:]]{4}$ ]]; then
    printf '%s\n' 'Set CAPTAIN_USB_VID and CAPTAIN_USB_PID to the assigned USB IDs (0x followed by four hex digits).' >&2
    exit 1
fi
if (( usb_vid == 0 || (usb_vid == 0x1209 && usb_pid == 0x0001) )); then
    printf '%s\n' 'The release requires an assigned USB VID/PID. 1209:0001 is reserved for private testing.' >&2
    exit 1
fi

cmake -S . -B build-release-host -G Ninja -DCAPTAIN_RP2040=OFF \
    -DCAPTAIN_RELEASE_TAG="$release_tag" -DCMAKE_BUILD_TYPE=Debug
cmake --build build-release-host
ctest --test-dir build-release-host --output-on-failure

pages=(examples/*/page*.txt examples/*/supersetup/page*.txt)
build-release-host/captain_check "${pages[@]}"
bun tests/test_editor_validator.ts "${pages[@]}"
bun tests/test_editor_parity.ts
bun tests/test_midi_monitor.ts
bun tests/test_setup_files.ts
bun tests/test_field_errors.ts

cmake -S . -B build-release -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DPICO_BOARD=pico -DPICO_SDK_PATH="$PICO_SDK_PATH" \
    -DCAPTAIN_RP2040=ON -DCAPTAIN_DEVICE=10s -DCAPTAIN_RAM_TRIAL=OFF -DCAPTAIN_ENABLE_CHARGE=OFF \
    -DCAPTAIN_RELEASE_TAG="$release_tag" -DCAPTAIN_USB_VID="$usb_vid" -DCAPTAIN_USB_PID="$usb_pid"
cmake --build build-release
python3 scripts/verify-release-uf2.py build-release/firmware/open_captain_10s.uf2

# Experimental RAM trials run from SRAM until power-off, so testers need no toolchain.
for model in 10s lite8 mini6 nano4 duo one expsw; do
    cmake -S . -B "build-release-ram-$model" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DPICO_BOARD=pico -DPICO_SDK_PATH="$PICO_SDK_PATH" \
        -DCAPTAIN_RP2040=ON -DCAPTAIN_DEVICE="$model" -DCAPTAIN_RAM_TRIAL=ON -DCAPTAIN_ENABLE_CHARGE=OFF \
        -DCAPTAIN_RELEASE_TAG="$release_tag" -DCAPTAIN_USB_VID="$usb_vid" -DCAPTAIN_USB_PID="$usb_pid"
    cmake --build "build-release-ram-$model"
    python3 scripts/verify-release-uf2.py --ram "build-release-ram-$model/firmware/open_captain_${model}_ram_trial.uf2"
done
