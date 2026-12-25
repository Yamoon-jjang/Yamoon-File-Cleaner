#!/bin/sh
set -e
cd "$(dirname "$0")/.." && mkdir -p out && x86_64-w64-mingw32-g++-win32 -O2 -std=c++17 -municode -static -Wall -Wno-misleading-indentation -Wno-unused-function -Wno-unused-variable tests/scan_cli.cpp src/scan.cpp src/rename.cpp src/archive.cpp src/epub.cpp src/doctext.cpp -o out/scan_cli.exe src/jpeg/libjpeg.a -lbcrypt -lole32 -lwindowscodecs -lshlwapi -lshell32 -luuid -lnormaliz
x86_64-w64-mingw32-g++-win32 -O2 -std=c++17 -municode -static -Wall -Wno-misleading-indentation -Wno-unused-function -Wno-unused-variable tests/name_test.cpp src/scan.cpp src/rename.cpp src/archive.cpp src/epub.cpp src/doctext.cpp -o out/name_test.exe src/jpeg/libjpeg.a -lbcrypt -lole32 -lwindowscodecs -lshlwapi -lshell32 -luuid -lnormaliz
