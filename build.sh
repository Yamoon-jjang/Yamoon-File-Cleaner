#!/bin/sh
# Windows용 exe 빌드 (리눅스 MinGW-w64 GCC 13). 야문 클린리더와 같은 옵션
set -e
cd "$(dirname "$0")/src"; mkdir -p ../out
CXX=${CXX:-x86_64-w64-mingw32-g++-win32}
x86_64-w64-mingw32-windres app.rc -O coff -o ../out/app.res
$CXX -O2 -std=c++17 -Wall -Wno-misleading-indentation -Wno-unused-function -municode -mwindows -static -s -Wl,--stack,8388608 -Wl,--major-subsystem-version,6 -Wl,--minor-subsystem-version,0 -Wl,--major-os-version,6 -Wl,--minor-os-version,0 -Wl,--tsaware -Wl,--dynamicbase -Wl,--nxcompat -Wl,--high-entropy-va \
  main.cpp scan.cpp rename.cpp archive.cpp epub.cpp doctext.cpp ../out/app.res -o ../out/YamoonFileCleaner.exe -lcomctl32 -lcomdlg32 -lshell32 -lgdi32 -lgdiplus -lmsimg32 -lole32 -luuid -lshlwapi jpeg/libjpeg.a -lbcrypt -lwindowscodecs -lnormaliz
