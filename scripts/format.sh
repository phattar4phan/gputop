#!/bin/sh
set -eu

find include src tests -name '*.c' -o -name '*.h' |
    xargs clang-format -i
