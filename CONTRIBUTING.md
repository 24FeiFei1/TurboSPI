# Contributing

Build on a Pi 5 with matching headers. Run \`make W=1\` and Linux \`scripts/checkpatch.pl --no-tree --file driver/turbospi.c\`. Use kernel style in the module. Keep clock experiments on \`experimental/60hz\`. Document the electrical interface and recovery procedure before proposing a hardware change.

For performance changes, include the same workload, format and frame count before and after the patch. Report transfer counts and error deltas separately from optical measurements. Regenerate plots with \`python3 scripts/graphics.py\` when the input data changes.

Submit changes under GPL-2.0-only and retain existing notices. Never submit private device logs, network addresses or credentials.
