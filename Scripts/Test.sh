#!/usr/bin/env bash
set -Eeuo pipefail

REPO_URL="https://github.com/carjam120443-netizen/CarsonOS-Hybrid.git"
TARGET_DIR="${CARSONOS_DIR:-"$HOME/CarsonOS-Hybrid"}"

if ! command -v git >/dev/null 2>&1; then
    if ! command -v apt-get >/dev/null 2>&1; then
        printf 'Error: Git is missing and this system does not provide apt-get. Install Git with your distribution package manager, then rerun this script.\n' >&2
        exit 1
    fi

    printf 'Git is not installed. Installing it with APT...\n'
    if [[ "$EUID" -eq 0 ]]; then
        apt-get update
        apt-get install -y git
    elif command -v sudo >/dev/null 2>&1; then
        sudo apt-get update
        sudo apt-get install -y git
    else
        printf 'Error: installing Git requires root privileges or sudo.\n' >&2
        exit 1
    fi
fi

if [[ -e "$TARGET_DIR" ]]; then
    printf 'Error: target path already exists: %s\n' "$TARGET_DIR" >&2
    printf 'Set CARSONOS_DIR to another path, or move the existing directory first.\n' >&2
    exit 1
fi

mkdir -p "$(dirname "$TARGET_DIR")"
git clone "$REPO_URL" "$TARGET_DIR"

printf '\nCarsonOS-Hybrid cloned successfully to: %s\n' "$TARGET_DIR"
printf 'Next: cd "%s" and follow the README build instructions.\n' "$TARGET_DIR"

if command -v fastfetch >/dev/null 2>&1; then
    fastfetch
elif command -v neofetch >/dev/null 2>&1; then
    neofetch
fi
