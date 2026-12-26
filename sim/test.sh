#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -f "$tmp/check" "$tmp/stat"; rmdir "$tmp"' EXIT
opts=()
if [[ -n ${IVL_ROOT:-} ]]; then
	opts+=(-B "$IVL_ROOT")
fi
for cfg in 16/2 18/2 24/2 24/4 16/1 24/3; do
	bpp=${cfg%/*}
	width=${cfg#*/}
	iverilog "${opts[@]}" -g2012 -s check -Pcheck.BPP="$bpp" \
		-Pcheck.WIDTH="$width" -o "$tmp/check" receiver.v check.sv
	vvp "$tmp/check"
	if command -v yosys >/dev/null; then
		yosys -Q -T -p "read_verilog receiver.v; chparam -set BPP $bpp -set WIDTH $width receiver; synth_gowin -family gw1n -top receiver -noiopads -nowidelut -noabc9; stat" > "$tmp/stat"
		awk '/^=== receiver ===/{a=1;stats=""} a && $2 ~ /^[0-9]+$/ && $1 ~ /^[A-Z]/ {stats=stats" "$1"="$2} a && $1 ~ /^[0-9]+$/ && $2 ~ /^[A-Z]/ {stats=stats" "$2"="$1} END{print "gw1n_estimate" stats}' "$tmp/stat"
	fi
done
