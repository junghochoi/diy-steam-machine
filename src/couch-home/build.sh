#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
"$(pkg-config --variable=libexecdir Qt6Core)/moc" main.cpp -o main.moc
g++ -std=c++17 -O2 -Wall -Wextra -fPIC main.cpp -o couch-home.new $(pkg-config --cflags --libs Qt6Core Qt6Gui Qt6Qml Qt6Quick Qt6Network Qt6DBus)
mv couch-home.new couch-home
