#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -eu
test "$(id -u)" = 0
systemctl stop turbospi.service || true
"$(dirname "$0")/rollback.sh" manual
rm -f /etc/systemd/system/turbospi{.timer,.service,-rollback.service}
rm -f /usr/local/lib/turbospi/{turbospi.ko,turbospi.dtbo,activate,rollback.sh,kernel,speed}
rm -f /var/lib/turbospi/in-progress
rmdir --ignore-fail-on-non-empty /usr/local/lib/turbospi /var/lib/turbospi || :
systemctl daemon-reload
