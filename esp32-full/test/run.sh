#!/bin/bash
# Runs the leak and calibration logic tests on a PC (no ESP32 needed)
set -e
cd "$(dirname "$0")"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
${CXX:-g++} -std=c++11 -Wall -Wextra -I../include test_logic.cpp ../src/LeakMonitor.cpp -o "$OUT/test_logic"
"$OUT/test_logic"
