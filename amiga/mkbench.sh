#!/bin/bash
cd "$(dirname "$0")"; T=${TOOLCHAIN:-/home/claude/amiga/bin}; O=${O:-/tmp/lynxami}; mkdir -p $O; P=$(ls $T | grep -m1 'gcc$')
CC="$T/$P -m68060 -msoft-float -mcrt=nix20 -O2 -fno-strict-aliasing -fomit-frame-pointer -Wall -DBENCH"
vasmm68k_mot -m68060 -Fhunk -quiet -DCPU_CMOS=1 -DMEM_MODE=1 -DIDLE_SKIP=1 -o $O/cpu.o ../src/cpu6502_060.asm && vasmm68k_mot -m68060 -Fhunk -quiet -o $O/suzya.o ../src/suzy_060.asm && vasmm68k_mot -m68060 -Fhunk -quiet -o $O/ioa.o ../src/io_060.asm || exit 1
for k in c asm; do D=; X=; [ $k = asm ] && { D=-DSUZY_ASM; X="$O/suzya.o $O/ioa.o"; }
 $CC $D -o $O/bench-$k bench.c ../src/core.c ../src/suzy.c ../src/eeprom.c ../src/gamedrive.c $O/cpu.o $X || exit 1; done; ls -l $O/bench-*
