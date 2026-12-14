#!/usr/bin/env bash
set -Eeuo pipefail

# Keep package-manager data in the user's home directory by default.
CARPKG_DIR="${CARPKG_DIR:-"${XDG_DATA_HOME:-"$HOME/.local/share"}/carpkg"}"

mkdir -p \
    "$CARPKG_DIR/packages" \
    "$CARPKG_DIR/cache" \
    "$CARPKG_DIR/metadata"

printf 'carpkg directories are ready at: %s\n' "$CARPKG_DIR"
