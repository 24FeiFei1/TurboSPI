#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:?provide an output directory}
mkdir -p "$out"
file="$out/turbospi-v0.2.0.tar.gz"
git archive --format=tar --prefix=TurboSPI/ HEAD -- driver scripts Makefile LICENSE NOTICE.md README.md | gzip -n >"$file"
hash=$(sha256sum "$file" | cut -d' ' -f1)
sed "s/@SHA256@/$hash/" scripts/download.sh >"$out/install.sh"
(cd "$out" && sha256sum turbospi-v0.2.0.tar.gz install.sh >SHA256SUMS)
