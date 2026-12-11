#!/bin/sh
# Cross-compile CATAPULT for Windows (x86_64) from Linux with MinGW-w64.
# Produces:
#   build-win/catapult.clap                                  (CLAP, a DLL)
#   build-win/CATAPULT.vst3/Contents/x86_64-win/CATAPULT.vst3
# Requires: g++-mingw-w64-x86-64. Static libgcc/libstdc++ so the target
# machine needs no MinGW runtime DLLs.
set -e
cd "$(dirname "$0")"
CXX="${CXX:-x86_64-w64-mingw32-g++}"
SDK=../deps/vst3sdk
mkdir -p build-win

STATIC="-static-libgcc -static-libstdc++"

# ---- CLAP ----
$CXX -O2 -std=c++17 -DUNICODE -D_UNICODE -Wall -I ../deps/clap-1.2.2/include -I ../src \
    -shared clap_plugin.cpp clap_gui_win32.cpp \
    -o build-win/catapult.clap $STATIC -lgdiplus -lgdi32 -luser32
echo "built build-win/catapult.clap"

# ---- VST3 ----
SDK_SRCS="
$SDK/base/source/baseiids.cpp
$SDK/base/source/fbuffer.cpp
$SDK/base/source/fdebug.cpp
$SDK/base/source/fdynlib.cpp
$SDK/base/source/fobject.cpp
$SDK/base/source/fstreamer.cpp
$SDK/base/source/fstring.cpp
$SDK/base/source/timer.cpp
$SDK/base/source/updatehandler.cpp
$SDK/base/thread/source/fcondition.cpp
$SDK/base/thread/source/flock.cpp
$SDK/pluginterfaces/base/conststringtable.cpp
$SDK/pluginterfaces/base/coreiids.cpp
$SDK/pluginterfaces/base/funknown.cpp
$SDK/pluginterfaces/base/ustring.cpp
$SDK/public.sdk/source/common/commoniids.cpp
$SDK/public.sdk/source/common/commonstringconvert.cpp
$SDK/public.sdk/source/common/memorystream.cpp
$SDK/public.sdk/source/common/pluginview.cpp
$SDK/public.sdk/source/common/threadchecker_win32.cpp
$SDK/public.sdk/source/vst/vstbus.cpp
$SDK/public.sdk/source/vst/vstcomponent.cpp
$SDK/public.sdk/source/vst/vstcomponentbase.cpp
$SDK/public.sdk/source/vst/vstinitiids.cpp
$SDK/public.sdk/source/vst/vstparameters.cpp
$SDK/public.sdk/source/vst/vstpresetfile.cpp
$SDK/public.sdk/source/vst/vstsinglecomponenteffect.cpp
$SDK/public.sdk/source/vst/utility/stringconvert.cpp
$SDK/public.sdk/source/main/pluginfactory.cpp
$SDK/public.sdk/source/main/moduleinit.cpp
$SDK/public.sdk/source/main/dllmain.cpp
"

$CXX -O2 -std=c++17 -DUNICODE -D_UNICODE -DRELEASE=1 -DNDEBUG -I $SDK -I ../src \
    -shared vst3_plugin.cpp $SDK_SRCS \
    -o build-win/CATAPULT.vst3.dll $STATIC -lgdiplus -lgdi32 -luser32 -lole32 -lshell32
echo "built build-win/CATAPULT.vst3.dll"

BUNDLE=build-win/CATAPULT.vst3
mkdir -p "$BUNDLE/Contents/x86_64-win"
cp build-win/CATAPULT.vst3.dll "$BUNDLE/Contents/x86_64-win/CATAPULT.vst3"
echo "bundle: $BUNDLE"
