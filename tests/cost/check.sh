#!/bin/sh
# tests/cost/check.sh [c++ compiler]: Chroma's process in 76 settings (every module's every effect still and swept,
# presets, heavy combinations, the shift row switching, no tempo), its output hashed, against ModFX v1.9.3's hashes
# (v1.9.3.txt, made by this bench on the released fx.cpp). Any change to fx.cpp that is meant to keep the sound must
# keep every line. The same bench built for the Blackfin (with a simulator that knows the 32-bit multiplies) also
# prints each setting's cycles a block.
set -e
HERE=$(cd "$(dirname "$0")" && pwd); FX=$(cd "$HERE/../.." && pwd); CXX=${1:-c++}
OUT=$(mktemp -d)
$CXX -std=gnu++11 -O2 -DON_MAC -I"$FX/chroma" -I"$FX/common" "$HERE/bench.cpp" "$FX/chroma/src/fx.cpp" -o "$OUT/bench"
"$OUT/bench" | cut -f1,2 > "$OUT/now.txt"
if diff "$HERE/v1.9.3.txt" "$OUT/now.txt"; then echo "cost: every setting as v1.9.3, sample for sample"; else echo "cost: DIFFERS from v1.9.3"; exit 1; fi
