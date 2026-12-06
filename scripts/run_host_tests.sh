#!/usr/bin/env bash
# Builds and runs the host-side tests of lib/mmc_core. No hardware involved.
# Usage (Linux or WSL): bash scripts/run_host_tests.sh
set -e
cd "$(dirname "$0")/.."
build=$(mktemp -d)
flags="-std=c++20 -O2 -Wall -Wextra -Werror -Wdouble-promotion"
echo "Compiler: $(g++ --version | head -1)"
echo "Flags: $flags"
g++ $flags -Ilib/mmc_core/include -Itests tests/host_tests.cpp -o "$build/host_tests"
vectors=validation_results/matlab_vectors.csv
if [ -f "$vectors" ]; then
    "$build/host_tests" "$vectors"
else
    "$build/host_tests"
fi
