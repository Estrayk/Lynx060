O=/tmp/lynxv; mkdir -p $O; cd /home/claude/lynx060/test; vasmm68k_mot -m68060 -Felf -quiet -o $O/v.o ../src/video_060.asm || exit 1
m68k-linux-gnu-gcc -m68060 -O2 -w -fleading-underscore -c video.c -o $O/t.o; m68k-linux-gnu-ld -r -o $O/all.o $O/v.o $O/t.o 2>/dev/null; m68k-linux-gnu-nm $O/all.o | awk '$1=="U"&&$2~/^_/{print $2" "substr($2,2)}' >$O/ren; echo "_main main" >>$O/ren
m68k-linux-gnu-objcopy --redefine-syms=$O/ren $O/all.o; m68k-linux-gnu-gcc -static -Wl,-z,execstack $O/all.o -o $O/video 2>/dev/null; qemu-m68k -cpu m68040 $O/video
