#!/bin/bash
# Test the control logic on this computer, no ESP32 needed. Requires g++.
set -e
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
g++ -std=c++17 -Wall -Imocks -I../../include -x c++ test_outputs.cpp \
    ../../src/AirBag.cpp ../../src/Compressor.cpp ../../src/AirRideWebServer.cpp ../../src/LeakMonitor.cpp -o "$OUT/test"
"$OUT/test"
