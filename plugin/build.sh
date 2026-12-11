#!/bin/sh
# Build the CATAPULT CLAP plugin (Linux, X11 GUI) and run tests.
# No JUCE. Requires: g++, libx11-dev, libcairo2-dev, curl (first build only).
set -e
cd "$(dirname "$0")"

if [ ! -d ../deps/clap-1.2.2 ]; then
    mkdir -p ../deps
    curl -sL https://codeload.github.com/free-audio/clap/tar.gz/refs/tags/1.2.2 -o ../deps/clap.tgz
    tar xzf ../deps/clap.tgz -C ../deps
fi

CXX="${CXX:-g++}"
FLAGS="-O2 -std=c++17 -Wall -I ../deps/clap-1.2.2/include -I ../src $(pkg-config --cflags freetype2)"

$CXX $FLAGS -fPIC -shared clap_plugin.cpp clap_gui_x11.cpp \
    -o catapult.clap -lX11 -lcairo -lfreetype -pthread
echo "built catapult.clap"

if [ "$1" = "test" ]; then
    $CXX $FLAGS host_test.cpp -o /tmp/egrin_host_test -ldl
    mkdir -p ../out
    (cd .. && /tmp/egrin_host_test plugin/catapult.clap)
fi
