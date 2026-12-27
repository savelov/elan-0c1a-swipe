#!/bin/bash
# Builds the plug-in, a replay version for tests, and fptool into build/. Run get-deps.sh first.
set -e
cd "$(dirname "$(readlink -f "$0")")"; R=$PWD/deps O=$PWD/build
[ -d "$R/usr" ] || { echo "run get-deps.sh first"; exit 1; }
L=$R/usr/lib/x86_64-linux-gnu; I=$R/usr/include; mkdir -p "$O/tod" "$O/replay"
G="-I$I/glib-2.0 -I$L/glib-2.0/include -I$I/gio-unix-2.0 -I$I/gusb-1 -I$I/json-glib-1.0 -I$I/libusb-1.0 -I$I/libfprint-2 -I$I/libfprint-2/tod-1 -I$I/gudev-1.0"
X="-std=c++17 -O3 -fPIC -fvisibility=hidden -Wall -I$I/opencv4 $G"; C="-O2 -fPIC -fvisibility=hidden -Wall $G"
g++ $X -c swipe_engine.cpp -o "$O/engine.o" & g++ $X -c swipe_bridge.cpp -o "$O/bridge.o" &
gcc $C -c elan_swipe.c -o "$O/drv.o" & gcc $C -DELAN_SWIPE_REPLAY -c elan_swipe.c -o "$O/drv_replay.o" &
for j in $(jobs -p); do wait $j; done
# installed runtime libraries, by file name
SYS="-l:libfprint-2-tod.so.1 -l:libfprint-2.so.2 -l:libgusb.so.2 -l:libgio-2.0.so.0 -l:libgobject-2.0.so.0 -l:libglib-2.0.so.0"
LIB="-L$L -lopencv_calib3d -lopencv_features2d -lopencv_imgproc -lopencv_core $SYS -Wl,-rpath-link,$L:$L/blas:$L/lapack -Wl,--disable-new-dtags,-rpath,\$ORIGIN/../elan-swipe-lib"
g++ -shared "$O/drv.o" "$O/engine.o" "$O/bridge.o" $LIB -Wl,--no-undefined -o "$O/tod/libelan_swipe.so"
g++ -shared "$O/drv_replay.o" "$O/engine.o" "$O/bridge.o" $LIB -Wl,--no-undefined -o "$O/replay/libelan_swipe.so"
gcc -O2 -Wall $G fptool.c $SYS -Wl,-rpath-link,$L -Wl,--disable-new-dtags,-rpath,\$ORIGIN/elan-swipe-lib -o "$O/fptool"
# the OpenCV libraries it needs go next to the plug-in, so that nothing has to be installed system-wide
mkdir -p "$O/elan-swipe-lib"
LD_LIBRARY_PATH=$L:$L/blas:$L/lapack ldd "$O/tod/libelan_swipe.so" | awk -v r="$R/" 'index($3, r) == 1 {print $3}' | while read -r f; do cp -L "$f" "$O/elan-swipe-lib/"; done
rm -f "$O"/*.o
! ldd "$O/tod/libelan_swipe.so" | grep 'not found'
echo "Built in $O"
