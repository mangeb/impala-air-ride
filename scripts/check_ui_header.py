#!/usr/bin/env python3
"""Check that html_content.h holds the current build of the web UI.

Usage: check_ui_header.py <built index.html> <html_content.h>
"""
import gzip
import re
import sys

built_path, header_path = sys.argv[1:3]

with open(built_path, "rb") as f:
    built = f.read()
with open(header_path) as f:
    array = f.read().split("PROGMEM = {", 1)[1]

embedded = gzip.decompress(bytes(int(b, 16) for b in re.findall(r"0x([0-9a-f]{2})", array)))

if embedded != built:
    sys.exit(
        f"{header_path} does not match the web UI source. "
        "Run esp32-full/html/build_header.sh and commit the result."
    )
print("Embedded UI matches the source.")
