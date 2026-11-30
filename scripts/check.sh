#!/usr/bin/env bash
# Local replacement for CI: formatting, a warning-free build, the full test
# suite, and (with --sanitize) the same suite under AddressSanitizer + UBSan.
#
#   bash scripts/check.sh             # format + build + tests
#   bash scripts/check.sh --sanitize  # also run the tests under ASan/UBSan

set -Eeuo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
cd -- "${ROOT}"

SANITIZE=0
[[ "${1:-}" == "--sanitize" ]] && SANITIZE=1

step() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }

GENERATOR=()
command -v ninja >/dev/null 2>&1 && GENERATOR=(-G Ninja)

if command -v clang-format >/dev/null 2>&1; then
    step "Checking formatting"
    find src tests -type f \( -name '*.cpp' -o -name '*.h' \) -print0 |
        xargs -0 clang-format --dry-run --Werror
else
    printf 'clang-format not installed, skipping the formatting check\n'
fi

step "Building (warnings are errors)"
cmake -S . -B build-check "${GENERATOR[@]}" -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
    -DCMAKE_CXX_FLAGS="-Werror" >/dev/null
cmake --build build-check --parallel

step "Running tests"
QT_QPA_PLATFORM=offscreen ctest --test-dir build-check --output-on-failure --parallel "$(nproc)"

if ((SANITIZE)); then
    step "Building with AddressSanitizer and UBSan"
    cmake -S . -B build-asan "${GENERATOR[@]}" -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
        -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined" \
        -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined" >/dev/null
    cmake --build build-asan --parallel

    step "Running tests under sanitizers"
    QT_QPA_PLATFORM=offscreen ctest --test-dir build-asan --output-on-failure --timeout 600
fi

step "All checks passed"
