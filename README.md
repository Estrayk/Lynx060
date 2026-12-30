# Lynx060

An Atari Lynx emulator for the Amiga, written for the 68060.

* The 65C02, Suzy (sprites, maths, collisions), the frequent I/O and the screen
  conversions are 68060 assembler; the rest is C.
* No MMU, no FPU. Everything goes through the system: Intuition, P96,
  audio.device, lowlevel.library.
* Graphics cards (P96) and AGA. Only what changed is sent to the screen.
* A window on the Workbench too, on screens of any depth (8, 15, 16, 24 or 32
  bits, or bitplanes), from 1x to 8x. If the card can scale by itself (P96
  PIP), the window can have any size at almost no cost, and keeps its shape.
* Or inside the picture of a Lynx, `CONSOLE`: `amiga/mkconsole.py` makes
  `Lynx060.console` from `amiga/console.png`, by Estrayk.
* Sound: each of the four Lynx channels has its own Paula channel; or AHI, 16 bit
  with the stereo and panning of the Lynx II (Paula's voices have a fixed side).
* Palette changes down the screen, on graphics cards and on AGA (8 bitplanes).
* The EEPROM of the cartridges that have one (93C46 to 93C86), kept in a `.sav`
  file next to the game.
* The SD card of the Lynx GameDrive cartridge, for demos that come as a `.lnx` and
  a `.dat`: files are read (not written) from the drawer of the `.lnx`.
* The window lists the games and shows pictures of them, read by the datatypes of
  the system from the drawer `Screenshots` (none are included).
* Games played with the console upright are turned, and so is the joystick.

## Needs

68060, AmigaOS 3.1 or better, AGA or a P96 graphics card, and the 512 byte
boot ROM of the Lynx as `lynxboot.img` next to the program. Neither the ROM nor
any game is included.

## Use

Start it from its icon and choose a drawer: the window lists the games in it and
in the drawers inside. Double click one, or choose it and press Return or Play.
The cursor keys move through the list (Shift: a page, Ctrl: to the end), Save
keeps the drawer, the game and the options. Shift-clicking a game starts it
right away. From the
Shell:

    Lynx060 [FILE] [BOOT rom] [AGA|RTG|WINDOW|OVERLAY|CONSOLE] [SCALE n]
            [PAL|NTSC] [NOCOPPER] [NOSOUND|PAULA|AHI]
            [ROTATE auto|none|left|right] [FRAMES n] [FAST]

On AGA the copper repeats each line with the bitplane modulos, which halves the
writes to chip memory; `NOCOPPER` writes every line instead. Esc leaves the game.

`WINDOW` opens a window on the default public screen, `OVERLAY` one that the
graphics card scales; `SCALE` is 1, 2, 3, 4, 6 or 8, less if it does not fit.

## Upright games

`ROTATE` or the window decide first, then the rotation byte of the `.lnx`
header, then a list of known cartridges by CRC32 (many dumps leave that byte at
zero).

## License and credits

Copyright (c) 2026 Estrayk. Developed with the help of Claude (Anthropic).

Lynx060 is free software: you can redistribute it and change it under the terms of the
GNU General Public License, version 3 or any later one. It comes without any
warranty. See `LICENSE`.

Lynx060 is not related to Atari. Atari, Lynx and their logos are trademarks of
their owners.

## Not there yet

ComLynx.

## Building

`amiga/build.sh` needs m68k-amigaos-gcc and vasmm68k_mot. `test/` compares the
assembler with plain C under qemu-m68k.
