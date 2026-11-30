#!/usr/bin/env bash

set -Eeuo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPOSITORY_ROOT="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"
OUTPUT_DIR="${REPOSITORY_ROOT}/dist"
BUILD_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/fylix-debian-build.XXXXXX")"
SOURCE_DIR="${BUILD_ROOT}/fylix"

cleanup() {
    rm -rf -- "${BUILD_ROOT}"
}

trap cleanup EXIT

if ! command -v dpkg-buildpackage >/dev/null 2>&1; then
    printf '%s\n' "Error: dpkg-buildpackage is not installed." >&2
    exit 1
fi

if ! command -v dh >/dev/null 2>&1; then
    printf '%s\n' "Error: debhelper is not installed." >&2
    exit 1
fi

if ! command -v cmake >/dev/null 2>&1 ||
   ! command -v ninja >/dev/null 2>&1; then
    printf '%s\n' "Error: CMake and Ninja are required." >&2
    exit 1
fi

mkdir -p -- "${SOURCE_DIR}" "${OUTPUT_DIR}"

tar \
    --exclude=.git \
    --exclude=build \
    --exclude=dist \
    --exclude=cmake-build-debug \
    --exclude=cmake-build-release \
    -C "${REPOSITORY_ROOT}" \
    -cf - . | tar -C "${SOURCE_DIR}" -xf -

cp -a -- "${SCRIPT_DIR}" "${SOURCE_DIR}/debian"

(
    cd -- "${SOURCE_DIR}"
    dpkg-buildpackage -us -uc -b
)

shopt -s nullglob
packages=("${BUILD_ROOT}"/*.deb)

if ((${#packages[@]} == 0)); then
    printf '%s\n' "Error: the Debian build completed without producing a .deb package." >&2
    exit 1
fi

for package in "${packages[@]}"; do
    cp -- "${package}" "${OUTPUT_DIR}/"
    printf 'Created package: %s\n' "${OUTPUT_DIR}/$(basename -- "${package}")"
done

printf 'Debian package build completed successfully.\n'
