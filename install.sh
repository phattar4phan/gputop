#!/bin/sh
set -eu

cd "$(dirname "$0")"

# the headers on nixos only exists inside a devShell
if command -v nix >/dev/null 2>&1 && [ -f flake.nix ]; then
    nix develop --command sh -c \
        'cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build'
else
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build
fi

dest=${GPUTOP_INSTALL_DIR:-"$HOME/.local/bin"}
mkdir -p "$dest"
cp build/gputop "$dest/gputop"
chmod +x "$dest/gputop"

case ":$PATH:" in
    *":$dest:"*)
        ;;
    *)
        printf 'not in PATH: export PATH="%s:$PATH"\n' "$dest"
        ;;
esac

printf 'installed: %s/gputop\n' "$dest"
printf 'run: gputop\n'