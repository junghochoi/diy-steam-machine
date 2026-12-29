#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
sudo pacman -S --needed base-devel python python-pip python-dbus python-gobject qt6-base qt6-declarative qt6-tools gtk3 xdg-utils
for file in /etc/udev/rules.d/70-joymote.rules /etc/modules-load.d/joymote.conf; do
  if [[ -e $file ]]; then
    cmp "${file##*/}" "$file" || { echo "Review existing $file before continuing"; exit 1; }
  else
    sudo install -Dm644 "${file##*/}" "$file"
  fi
done
sudo udevadm control --reload-rules
sudo modprobe uinput
sudo udevadm trigger --action=change --sysname-match=uinput
sudo udevadm settle
exec ./install.sh "$@"
