#!/bin/sh
# Runs synchronously during boot (aetherd run_modules) before the desktop starts.
echo "aether-sample: post-fs-data ran at $(date 2>/dev/null || echo boot)" >> /var/log/modules.log
