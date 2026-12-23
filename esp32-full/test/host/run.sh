#!/bin/bash
# Test the control logic on this computer, no ESP32 needed. Requires g++.
set -e
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
# Used only when there is no local include/secrets.h
cp ../../include/secrets.example.h "$OUT/secrets.h"
# test_board <name> <flags>: build and run for one kind of hardware
test_board() {
    echo "== $1 =="
    g++ -std=c++17 -Wall "${@:2}" -Imocks -I../../include -I"$OUT" -x c++ test_outputs.cpp \
        ../../src/AirBag.cpp ../../src/Compressor.cpp ../../src/AirRideWebServer.cpp ../../src/LeakMonitor.cpp -o "$OUT/test"
    "$OUT/test"
}
test_board "relay modules" -DREST_LEVEL=HIGH
test_board "custom board" -DCUSTOM_BOARD -DREST_LEVEL=LOW
