#!/data/data/com.termux/files/usr/bin/sh
# Open a shell inside the Aether proot rootfs (for CLI: aet / avm / abcc / aot).
DIR="${PREFIX:-/data/data/com.termux/files/usr}/opt/aether-proot/rootfs"
exec proot --link2symlink -0 -r "$DIR" -b /dev -b /proc -b /sys -b "$HOME" -b /sdcard -b /storage \
  -w /home/aether /usr/bin/env -i HOME=/home/aether USER=aether PATH=/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin TERM=xterm-256color \
  /bin/sh -l "$@"
