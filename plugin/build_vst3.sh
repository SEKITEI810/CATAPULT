#!/bin/sh
# Build the CATAPULT VST3 plug-in (Linux) directly against the Steinberg
# VST3 SDK sources (no SMTG CMake modules needed).
# Requires: g++, libx11-dev, libcairo2-dev, and the SDK in ../deps/vst3sdk
# (base, pluginterfaces, public.sdk). Fetch with:
#   git clone --depth 1 --recursive https://github.com/steinbergmedia/vst3sdk.git deps/vst3sdk
set -e
cd "$(dirname "$0")"
SDK=../deps/vst3sdk
if [ ! -f "$SDK/public.sdk/source/vst/vstsinglecomponenteffect.cpp" ]; then
    echo "VST3 SDK not found in $SDK — clone it first (see header of this script)." >&2
    exit 1
fi

CXX="${CXX:-g++}"
FLAGS="-O2 -std=c++17 -fPIC -DRELEASE=1 -DNDEBUG -I $SDK -I ../src $(pkg-config --cflags freetype2)"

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
$SDK/public.sdk/source/common/threadchecker_linux.cpp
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
$SDK/public.sdk/source/main/linuxmain.cpp
"

mkdir -p build-vst3
$CXX $FLAGS -shared vst3_plugin.cpp $SDK_SRCS \
    -o build-vst3/catapult.so -lX11 -lcairo -lfreetype -pthread -ldl
echo "built build-vst3/catapult.so"

# Assemble the .vst3 bundle layout hosts expect on Linux.
BUNDLE=build-vst3/CATAPULT.vst3
mkdir -p "$BUNDLE/Contents/x86_64-linux"
cp build-vst3/catapult.so "$BUNDLE/Contents/x86_64-linux/CATAPULT.so"
echo "bundle: $BUNDLE"

if [ "$1" = "test" ]; then
    $CXX $FLAGS vst3_host_test.cpp $SDK_SRCS \
        -o /tmp/egrin_vst3_test -lX11 -lcairo -lfreetype -pthread -ldl
    (cd .. && /tmp/egrin_vst3_test plugin/build-vst3/catapult.so)
fi
