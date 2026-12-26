#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Direct KMS needs DRM master. Use only on an idle desktop after saving work.
set -eu
cd "$(dirname "$0")/.."
if [ "$#" = 0 ]; then
    echo 'Specify one or more durations in seconds, for example 1800 or 7200 or 86400.' >&2
    exit 2
fi
for duration in "$@"; do
    [[ "$duration" =~ ^[1-9][0-9]{0,4}$ ]] && (( duration <= 86400 )) || exit 2
done
test "$(id -u)" = 0
user=$(stat -c '%U' .)
test "$user" != root
test -r /sys/bus/spi/devices/spi0.0/metrics
test -x bench/flip
systemctl is-active --quiet ssh
# Keep the watchdog and restoration independent of the SSH session.
# shellcheck disable=SC2016
systemd-run --unit=turbospi-stress --collect --property=RuntimeMaxSec=28h \
    --property=TimeoutStopSec=25s --working-directory="$PWD" \
    /bin/bash -ec '
    trap "systemctl start --no-block lightdm.service" EXIT
    systemctl stop lightdm.service
    for _ in {1..30}; do
        if [ "$(cat /sys/module/turbospi/refcnt)" = 0 ]; then break; fi
        sleep .3
    done
    runuser -u "$1" -- ./bench/endurance.py "${@:2}"
    ' _ "$user" "$@"
