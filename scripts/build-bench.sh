#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

build_dir=${1:-build-bench}
: "${PICO_SDK_PATH:?Set PICO_SDK_PATH to a Pico SDK checkout with TinyUSB initialized}"

usb_vid=${CAPTAIN_USB_VID:-}
usb_pid=${CAPTAIN_USB_PID:-}
if [[ -n $usb_vid || -n $usb_pid ]]; then
    if [[ ! $usb_vid =~ ^0[xX][[:xdigit:]]{4}$ || ! $usb_pid =~ ^0[xX][[:xdigit:]]{4}$ ]]; then
        printf '%s\n' 'Set both CAPTAIN_USB_VID and CAPTAIN_USB_PID to four-digit hexadecimal values with a 0x prefix.' >&2
        exit 1
    fi
    if (( usb_vid == 0x1209 && usb_pid == 0x0001 )); then
        printf '%s\n' 'Omit CAPTAIN_USB_VID and CAPTAIN_USB_PID to use the private test pair.' >&2
        exit 1
    fi
fi

cmake -S . -B "$build_dir/host" -G Ninja -DCAPTAIN_RP2040=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build "$build_dir/host"
ctest --test-dir "$build_dir/host" --output-on-failure

pages=(examples/*/page*.txt examples/*/supersetup/page*.txt)
"$build_dir/host/captain_check" "${pages[@]}"
node tests/test_editor_validator.cjs "${pages[@]}"
node tests/test_midi_monitor.cjs

for ram_trial in OFF ON; do
    variant=rp2040
    if [[ $ram_trial == ON ]]; then
        variant=ram
    fi
    cmake -S . -B "$build_dir/$variant" -G Ninja \
        -DCMAKE_BUILD_TYPE=Release -DPICO_BOARD=pico -DPICO_SDK_PATH="$PICO_SDK_PATH" \
        -DCAPTAIN_RP2040=ON -DCAPTAIN_RAM_TRIAL="$ram_trial" -DCAPTAIN_ENABLE_CHARGE=OFF \
        -DCAPTAIN_USB_VID="${usb_vid:-0x1209}" -DCAPTAIN_USB_PID="${usb_pid:-0x0001}"
    cmake --build "$build_dir/$variant"
done

python3 scripts/package-bench.py "$build_dir" "$PICO_SDK_PATH"
