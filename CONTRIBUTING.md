# Contributing

Build on a Pi 5 with matching headers. Run \`make W=1\` and Linux \`scripts/checkpatch.pl --no-tree --file driver/turbospi.c\`. Use kernel style in the module. Keep clock experiments on \`experimental/60hz\`. Document the electrical interface and recovery procedure before proposing a hardware change.

For performance changes, include the same workload, format and frame count before and after the patch. Report transfer counts and error deltas separately from optical measurements. Regenerate plots with \`python3 scripts/graphics.py\` when the input data changes.

Submit changes under GPL-2.0-only and retain existing notices. Never submit private device logs, network addresses or credentials.

## Validation scope

GitHub Actions builds the userspace benchmark and overlay, checks Linux style, validates the scripts, runs the optical decoder's synthetic tests and reproduces the SVGs. The experimental branch also checks the clock model. Use the Actions tab to run these checks manually. Hosted checks provide no evidence of SPI transfers or panel output.

Build the kernel module on the target board with matching headers. Record the running kernel, DT overlay, controller source rate and divider, then verify the desktop and remote access after reboot. Remove machine identifiers before submitting results.
