#!/bin/sh
# assembler inner loops against the C ones
cd "$(dirname "$0")"; O=${O:-/tmp/lynx}/lines; mkdir -p $O
vasmm68k_mot -m68060 -Felf -quiet -o $O/a.o ../src/suzy_060.asm || exit 1
m68k-linux-gnu-gcc -m68060 -O2 -w -fno-strict-aliasing -fleading-underscore -c lines.c -o $O/l.o || exit 1
m68k-linux-gnu-gcc -m68060 -O2 -w -fleading-underscore -DNOTHING -x c - -c -o $O/e.o <<X
#include "../src/lynx.h"
struct lynx L;
X
m68k-linux-gnu-ld -r -o $O/all.o $O/a.o $O/l.o $O/e.o 2>/dev/null
m68k-linux-gnu-nm $O/all.o | awk '$1=="U"&&$2~/^_/{print $2" "substr($2,2)}' >$O/ren; echo "_main main" >>$O/ren
m68k-linux-gnu-objcopy --redefine-syms=$O/ren $O/all.o; m68k-linux-gnu-gcc -static -Wl,-z,execstack $O/all.o -o $O/lines 2>/dev/null; qemu-m68k -cpu m68040 $O/lines
