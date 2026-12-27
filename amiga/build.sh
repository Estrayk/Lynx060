#!/bin/bash
# build.sh - needs m68k-amigaos-gcc (TOOLCHAIN) and vasmm68k_mot
cd "$(dirname "$0")"; T=${TOOLCHAIN:-/home/claude/amiga/bin}; O=${O:-/tmp/lynxami}; mkdir -p $O
CC="$T/m68k-amigaos-gcc -m68060 -msoft-float -mcrt=nix20 -O2 -fno-strict-aliasing -fomit-frame-pointer -Wall -Wno-pointer-sign -DSUZY_ASM"
V="vasmm68k_mot -m68060 -Fhunk -quiet"
$V -DCPU_CMOS=1 -DMEM_MODE=1 -DIDLE_SKIP=1 -o $O/cpu.o ../src/cpu6502_060.asm || exit 1
for f in suzy io video; do $V -o $O/$f.a.o ../src/${f}_060.asm || exit 1; done
$CC -s -o $O/Lynx060 main.c window.c console.c ahi.c games.c shots.c ../src/core.c ../src/suzy.c ../src/eeprom.c ../src/gamedrive.c $O/cpu.o $O/suzy.a.o $O/io.a.o $O/video.a.o || exit 1
ls -l $O/Lynx060
