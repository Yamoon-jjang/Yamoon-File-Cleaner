#!/bin/sh
# Windows용 exe 빌드 (리눅스 MinGW-w64 GCC 13). 야문 클린리더와 같은 옵션
set -e
cd "$(dirname "$0")/src"; mkdir -p ../out
CXX=${CXX:-x86_64-w64-mingw32-g++-win32}
# 빌드 번호: GitHub Actions의 실행 번호. 같은 버전을 다시 올려도 늘 커지므로 [정보] 창에서 최종본인지 알 수 있다. 여기서 직접 빌드하면 0(시험본)
printf '#define BUILD_NO %s\n#define BUILD_SHA L"%s"\n#define BUILD_UTC %sLL\n' "${GITHUB_RUN_NUMBER:-0}" "$(printf %.8s "${GITHUB_SHA:-}")" "$(date +%s)" > ../out/build_info.h
x86_64-w64-mingw32-windres -DBUILD_NO=${GITHUB_RUN_NUMBER:-0} app.rc -O coff -o ../out/app.res
$CXX -O2 -std=c++17 -Wall -Wno-misleading-indentation -Wno-unused-function -I../out -municode -mwindows -static -s -Wl,--stack,8388608 -Wl,--major-subsystem-version,6 -Wl,--minor-subsystem-version,0 -Wl,--major-os-version,6 -Wl,--minor-os-version,0 -Wl,--tsaware -Wl,--dynamicbase -Wl,--nxcompat -Wl,--high-entropy-va \
  main.cpp scan.cpp rename.cpp archive.cpp epub.cpp doctext.cpp ../out/app.res -o ../out/YamoonFileCleaner.exe -lcomctl32 -lcomdlg32 -lshell32 -lgdi32 -lgdiplus -lmsimg32 -lole32 -luuid -lshlwapi jpeg/libjpeg.a -lbcrypt -lwindowscodecs -lnormaliz
