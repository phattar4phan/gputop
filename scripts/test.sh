#!/bin/sh
set -eu

cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure

if command -v valgrind >/dev/null 2>&1; then
    valgrind --error-exitcode=99 --leak-check=full \
        ./build/test_fixtures >/dev/null

    valgrind --error-exitcode=99 --leak-check=full \
        ./build/test_mock >/dev/null
fi
