#!/bin/sh
# Builds Meshmixtended.exe and MeshmixtendedCore.dll. Needs Python with: pip install ziglang==0.17.1
set -e
cd "$(dirname "$0")"
CXX="python3 -m ziglang c++ -target x86_64-windows-gnu -std=c++20 -O2 -DUNICODE -D_UNICODE -Wall -Wextra -Wno-missing-field-initializers -Wno-cast-function-type-mismatch -s"
RC="python3 -m ziglang rc /:no-preprocess /:auto-includes none"
$RC /fo app.res src/res/app.rc
$RC /fo core.res src/res/core.rc
$CXX -Wl,--subsystem,windows src/main.cpp app.res -o Meshmixtended.exe -luser32 -lshell32 -lole32 -luuid -lcomdlg32 -lws2_32 -lversion -liphlpapi
$CXX -shared src/core/core.cpp core.res -o MeshmixtendedCore.dll -luser32 -lshell32 -lole32 -luuid
rm -f app.res core.res
