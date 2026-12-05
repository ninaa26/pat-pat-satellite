#!/usr/bin/env zsh
# Compiles the pure logic for the laptop and runs it.
set -e
cd "${0:A:h}/.."
mkdir -p build-test
# The newest macOS SDK trips this Mac's linker, so take the newest one that links
for s in /Library/Developer/CommandLineTools/SDKs/MacOSX26*.sdk; do export SDKROOT=$s; done
cc -O2 -Wall -Wextra -o build-test/test_logic test/test_logic.c src/foc_math.c src/pointing.c src/wings.c -lm
./build-test/test_logic
