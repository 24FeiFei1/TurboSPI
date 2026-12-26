#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Disable future starts. Never remove unrelated overlays or force a busy module.
set -eu
systemctl disable --now turbospi.timer || true
if test -e /var/lib/turbospi/in-progress || test "${1:-manual}" = manual; then
    if dtoverlay -l | tail -1 | grep -Eq '^[0-9]+:[[:space:]]+turbospi([[:space:]]|$)'; then
        dtoverlay -r turbospi
    fi
    if test -e /sys/module/turbospi && ! rmmod turbospi; then
        echo 'Module remains referenced. Reboot after saving work to release it.' >&2
    fi
fi
