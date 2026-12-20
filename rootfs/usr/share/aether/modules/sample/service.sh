#!/bin/sh
# Runs in the background for as long as the system is up.
i=0
while [ $i -lt 100000 ]; do
  echo "aether-sample: heartbeat $i" >> /var/log/modules.log
  i=$((i + 1))
  sleep 60
done
