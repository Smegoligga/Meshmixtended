#!/bin/sh
# Builds Meshmixtended.exe and MeshmixtendedCore.dll. Needs Python with: pip install ziglang==0.17.1
set -e
cd "$(dirname "$0")"
CXX="python3 -m ziglang c++ -target x86_64-windows-gnu -std=c++20 -O2 -DUNICODE -D_UNICODE -Wall -Wextra -Wno-missing-field-initializers -Wno-cast-function-type-mismatch -s"
$CXX -Wl,--subsystem,windows src/main.cpp -o Meshmixtended.exe -luser32 -lshell32 -lole32 -luuid -lcomdlg32 -lws2_32 -lversion -liphlpapi
$CXX -shared src/core/core.cpp -o MeshmixtendedCore.dll -luser32 -lshell32 -lole32 -luuid
