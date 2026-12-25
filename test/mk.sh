#!/bin/sh
# builds the test programs for qemu-m68k; ASM=1 uses the assembler sprite engine
cd "$(dirname "$0")"; V=${VASM:-vasmm68k_mot}; O=${O:-/tmp/lynx}; mkdir -p $O
CC="m68k-linux-gnu-gcc -m68060 -O2 -Wall -fno-strict-aliasing -fleading-underscore"
[ "$ASM" ] && CC="$CC -DSUZY_ASM $DEF"
$V -m68060 -Felf -quiet -DCPU_CMOS=1 -DMEM_MODE=1 -DIDLE_SKIP=${IDLE:-1} -o $O/cpu.o ../src/cpu6502_060.asm || exit 1
OB="$O/cpu.o"; [ "$ASM" ] && { $V -m68060 -Felf -quiet -o $O/ioa.o ../src/io_060.asm || exit 1; OB="$OB $O/ioa.o"; $V -m68060 -Felf -quiet -o $O/suzya.o ../src/suzy_060.asm || exit 1; OB="$OB $O/suzya.o"; }
for f in ${CORE:-../src/core.c} ${SUZY:-../src/suzy.c} ../src/eeprom.c ../src/gamedrive.c; do $CC -c $f -o $O/$(basename $f .c | sed s/suzyst/suzy/).o || exit 1; done
for p in "$@"; do $CC -c $p.c -o $O/$p.o || exit 1
 m68k-linux-gnu-ld -r -o $O/all.o $OB $O/core.o $O/suzy.o $O/eeprom.o $O/gamedrive.o $O/$p.o || exit 1
 m68k-linux-gnu-nm $O/all.o | awk '$1=="U"&&$2~/^_/{print $2" "substr($2,2)}' >$O/ren; echo "_main main" >>$O/ren
 m68k-linux-gnu-objcopy --redefine-syms=$O/ren $O/all.o; m68k-linux-gnu-gcc -m68060 -static -Wl,-z,execstack $O/all.o -o $O/$p 2>&1 | grep -v "warning\|NOTE"
done
