#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail

main() (
    case "${1:-install}" in
        uninstall) exec sudo /usr/local/sbin/turbospi-uninstall ;;
        install) ;;
        *) echo 'Use install or uninstall' >&2; exit 2 ;;
    esac
    if (( EUID == 0 )); then
        echo 'Run from a regular user account with sudo access.' >&2
        exit 2
    fi
    umask 077
    tmp=$(mktemp -d /tmp/turbospi.XXXXXXXX)
    trap 'rm -rf -- "$tmp"' EXIT
    cd "$tmp"
    curl --proto '=https' --proto-redir '=https' --retry 2 -fsSL \
        'https://github.com/24FeiFei1/TurboSPI/releases/download/v0.2.0/turbospi-v0.2.0.tar.gz' -o source.tar.gz
    echo '@SHA256@  source.tar.gz' | sha256sum --check -
    tar --no-same-owner -xzf source.tar.gz
    bash TurboSPI/scripts/install.sh "${2:-100000000}"
)
main "$@"
