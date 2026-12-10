#!/bin/sh
# build-mac.sh: ViceHook.dll (and tests/softtest.exe) built on macOS with the compilers larp's macOS route uses
# (Homebrew clang and mingw-w64, through larp's wrappers), for running under Wine there. Output in build-mac/.
#   LARP=<larp checkout> [MINHOOK=<minhook checkout, ../minhook>] sh build-mac.sh
set -e
cd "$(dirname "$0")"
: "${LARP:?set LARP to a checkout of larp: its tools/macos/gnullvm-cc.sh and gnullvm-cxx.sh are the compilers}"
CC="$LARP/tools/macos/gnullvm-cc.sh"; CXX="$LARP/tools/macos/gnullvm-cxx.sh"
MH="${MINHOOK:-../minhook}"; O=build-mac; mkdir -p "$O"
CXXFLAGS="-std=c++17 -O2 -DNOMINMAX -DWIN32_LEAN_AND_MEAN -fms-extensions -include share.h -Wno-unknown-pragmas -I sdk/inc -I src -I $MH/include"
for f in buffer hook trampoline hde/hde64; do "$CC" -O2 -I "$MH/include" -c "$MH/src/$f.c" -o "$O/mh-$(basename $f).o"; done
for f in core overlay console trace input spawn; do "$CXX" $CXXFLAGS -c "src/$f.cpp" -o "$O/$f.o"; done
LIBS="-ld2d1 -ldwrite -lwindowscodecs -lole32 -luuid -lgdi32 -luser32 -lpsapi -lstdc++ -static"
"$CC" -shared -o "$O/ViceHook.dll" "$O"/core.o "$O"/overlay.o "$O"/console.o "$O"/trace.o "$O"/input.o "$O"/spawn.o "$O"/mh-*.o $LIBS
"$CXX" $CXXFLAGS -municode -c tests/softtest.cpp -o "$O/softtest.o"
"$CC" -municode -o "$O/softtest.exe" "$O/softtest.o" $LIBS
ls -la "$O"/ViceHook.dll "$O"/softtest.exe | awk '{print $5, $9}'
