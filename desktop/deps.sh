#!/bin/sh
# Compile the original stand-alone programs. Run from a clean build directory.
set -eu
mkdir -p bin lz4/lib lz4/include
cp lz4-1.10.0/lib/lz4.h lz4-1.10.0/lib/lz4hc.h lz4/include
cc -O3 -fPIC -c lz4-1.10.0/lib/lz4.c -o lz4.o
cc -O3 -fPIC -c lz4-1.10.0/lib/lz4hc.c -o lz4hc.o
ar crs lz4/lib/liblz4.a lz4.o lz4hc.o
case "$(uname -s)" in
  Darwin) cc -dynamiclib lz4.o -o bin/lz4.dylib
          flags="" ;;
  *) cc -shared -static lz4.o -o bin/lz4.dll
     flags="-static" ;;
esac
cd ndstool-*/source
for unit in *.c; do cc -O2 -c "$unit"; done
c++ -O2 -std=gnu++17 -DPACKAGE_VERSION='"2.3.1"' *.cpp *.o $flags -o ../../bin/ndstool
