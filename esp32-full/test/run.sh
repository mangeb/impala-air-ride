#!/bin/bash
# Runs the leak and calibration logic tests on a PC (no ESP32 needed)
set -e
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
# config.h needs secrets.h; the placeholders are enough for these tests
cp ../include/secrets.example.h "$OUT/secrets.h"
${CXX:-g++} -std=c++11 -Wall -Wextra -I../include -I"$OUT" test_logic.cpp ../src/LeakMonitor.cpp -o "$OUT/test_logic"
"$OUT/test_logic"
