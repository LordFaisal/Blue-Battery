#!/bin/sh
# Blue Battery - Copyright (C) 2026 LordFaisal
# SPDX-License-Identifier: GPL-3.0-only
# Additional attribution term (GPL section 7(b)): see NOTICE.
# Builds build-linux/blue-battery. Dependencies:
#   Debian/Ubuntu: sudo apt install g++ cmake pkg-config libx11-dev libcairo2-dev libdbus-1-dev
#   Fedora:        sudo dnf install gcc-c++ cmake pkgconf libX11-devel cairo-devel dbus-devel
#   Arch:          sudo pacman -S gcc cmake pkgconf libx11 cairo dbus
set -e
cd "$(dirname "$0")"
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build-linux --parallel
ls -l build-linux/blue-battery
