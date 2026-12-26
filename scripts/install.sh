#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
if (( EUID == 0 )); then
    echo 'Run as a normal user. The installer invokes sudo for system changes.' >&2
    exit 2
fi
speed=${1:-100000000}
case "$speed" in 20000000|25000000|34000000|50000000|100000000) ;; *) exit 2;; esac
sudo /usr/bin/python3 -I scripts/manage.py prepare
make -j2 module driver/turbospi.dtbo
sudo /usr/bin/python3 -I scripts/manage.py install "$speed"
