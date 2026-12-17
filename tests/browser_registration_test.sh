#!/bin/sh
# Host integration test: the real Common browser, input, video and footer
# run with a scripted SD directory and hardware input stub, in HID and MSC modes.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for unit in ui_input ui_video ui_widgets ui_browser_chrome; do
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pthread -fsanitize=undefined \
        -DCH_LAUNCHER_COMMON=1 -Itests/browser_stubs \
        -c "src/ui/$unit.c" -o "$tmp/$unit.o"
done
for hid in -DHID ''; do
    "${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -Wno-format-truncation \
        -pthread -fsanitize=undefined -DCH_LAUNCHER_COMMON=1 '-DDEP_EXT="m2p2"' $hid \
        -Itests/browser_stubs -Isrc -Idrivers/fatfs -Idrivers/nespad -Idrivers/usb \
        src/main.cpp tests/browser_registration_test.cpp "$tmp"/*.o -o "$tmp/test"
    "$tmp/test"
done
echo "browser_registration_test: OK (HID and MSC)"
