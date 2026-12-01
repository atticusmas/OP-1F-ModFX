#!/bin/sh
# Build and run the host tests inside Docker: tests/run.sh <open-field checkout> [<open-xy checkout>]
# open-xy defaults to <open-field>/open-xy (the checkout open-field's build already needs). Screen shots go to build/shots
# (or $SHOTS).
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
OF=$(cd "$1" && pwd)
OX=$(cd "${2:-$OF/open-xy}" && pwd)
docker build -q --platform linux/386 -t op1f-modfx-test "$HERE/tests" >/dev/null
mkdir -p "${SHOTS:-$HERE/build/shots}"
docker run --rm --platform linux/386 -v "${SHOTS:-$HERE/build/shots}":/work/shots -v "$HERE":/work/fx:ro \
  -v "$OF/module":/work/module:ro -v "$OX/sdk/platform/opxy-1.2.1":/work/platform:ro \
  op1f-modfx-test sh -c '
    set -e
    # The base font, from open-field (MIT): its table and sizes, for the screen shots only.
    python3 - <<PY
import re
s = open("/work/module/build_r6b_paint.cpp").read()
sizes = re.search(r"enum \{ GLYPH_WIDE = 5.*?\};", s).group(0)
table = re.search(r"static const u8 FONT\[GLYPHS\]\[GLYPH_TALL\] = \{.*?\n\};", s, re.S).group(0)
open("/tmp/font.h", "w").write("typedef unsigned char u8;\n" + sizes + "\n" + table + "\n")
PY
    for e in lint:LintFx:0 chroma:ChromaFx:1; do
      n=${e%%:*}; t=${e#*:}; t=${t%%:*}; tr=${e##*:}
      F="-std=gnu++11 -O2 -Wall -Werror -Wno-unused-variable -Wno-unused-function -DOP1F_HOST
         -I/work/module -I/work/fx/common -I/work/fx/$n -I/work/fx/tests -I/work/platform
         -DFX_NS=$n -DFX_TYPE=$t -DFX_CARD=op1f_card_$n -DFX_TRANSPORT=$tr -DEFFECT_PACK=\"pack.cpp\""
      g++ $F -c /work/fx/$n/src/fx.cpp -o /tmp/$n-fx.o
      g++ $F -c /work/fx/$n/src/display.cpp -o /tmp/$n-display.o
      g++ $F /work/fx/tests/parity.cpp /tmp/$n-fx.o /tmp/$n-display.o -o /tmp/$n-parity
      echo "== $n: parity"
      /tmp/$n-parity
      g++ $F -DHOST_FONT=\"/tmp/font.h\" /work/fx/tests/shot.cpp /tmp/$n-fx.o /tmp/$n-display.o -o /tmp/$n-shot
      echo "== $n: screens"
      /tmp/$n-shot /work/shots
    done'
