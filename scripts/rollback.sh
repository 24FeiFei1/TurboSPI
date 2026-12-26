#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
# Leave any referenced KMS device attached until a normal reboot.
set -eu
systemctl disable --now turbospi.timer
echo 'TurboSPI disarmed. Save work and reboot to restore the original display.'
