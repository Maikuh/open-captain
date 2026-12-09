#!/usr/bin/env bash
# Usage: bash scripts/install-rp2040-toolchain.sh DESTINATION
# Installs the pinned Arm GNU toolchain and Pico SDK so CI and release builds match.
# On GitHub Actions it also adds the compiler to PATH and sets PICO_SDK_PATH.
set -euo pipefail

destination=${1:?Usage: bash scripts/install-rp2040-toolchain.sh DESTINATION}
arm_version=14.3.rel1
arm_archive=arm-gnu-toolchain-$arm_version-x86_64-arm-none-eabi.tar.xz
arm_sha256=8f6903f8ceb084d9227b9ef991490413014d991874a1e34074443c2a72b14dbd
sdk_commit=a1438dff1d38bd9c65dbd693f0e5db4b9ae91779 # Pico SDK 2.2.0

mkdir -p "$destination"
curl --fail --silent --show-error --location --retry 3 \
    "https://developer.arm.com/-/media/Files/downloads/gnu/$arm_version/binrel/$arm_archive" \
    --output "$destination/$arm_archive"
echo "$arm_sha256  $destination/$arm_archive" | sha256sum --check
tar -xf "$destination/$arm_archive" -C "$destination"
compiler_bin="$destination/${arm_archive%.tar.xz}/bin"

sdk="$destination/pico-sdk"
git init --quiet "$sdk"
git -C "$sdk" fetch --quiet --depth 1 https://github.com/raspberrypi/pico-sdk.git "$sdk_commit"
git -C "$sdk" checkout --quiet FETCH_HEAD
git -C "$sdk" submodule update --init --depth 1 lib/tinyusb

if [[ -n ${GITHUB_PATH:-} ]]; then
    echo "$compiler_bin" >> "$GITHUB_PATH"
    echo "PICO_SDK_PATH=$sdk" >> "$GITHUB_ENV"
else
    printf 'export PATH="%s:$PATH"\nexport PICO_SDK_PATH="%s"\n' "$compiler_bin" "$sdk"
fi
