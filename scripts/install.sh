#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Run make as the user first. Install for the NEXT boot, not mid-session.
set -eu
cd "$(dirname "$0")/.."
test "$(id -u)" = 0
umask 022
grep -aq 'Raspberry Pi 5' /proc/device-tree/model
test "$(modinfo -F vermagic driver/turbospi.ko | cut -d' ' -f1)" = "$(uname -r)"
speed=${1:-20000000}
case "$speed" in 20000000|25000000|34000000|50000000|100000000) ;; *) exit 2;; esac
systemctl is-enabled --quiet ssh.service
dest=/usr/local/lib/turbospi
install -d -m 755 "$dest" /var/lib/turbospi
install -m 644 driver/turbospi.{ko,dtbo} "$dest/"
install -m 755 scripts/{activate,rollback.sh} "$dest/"
install -m 644 scripts/turbospi{.service,-rollback.service,.timer} /etc/systemd/system/
uname -r >"$dest/kernel"
echo "$speed" >"$dest/speed"
rm -f /var/lib/turbospi/in-progress
systemctl daemon-reload
systemd-analyze verify turbospi.service turbospi.timer turbospi-rollback.service
systemctl enable turbospi.timer
