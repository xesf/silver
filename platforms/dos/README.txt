Silver for MS-DOS

You need your own copy of the game, a Pentium or later, 64 MB of memory,
and a video card with a VESA 2.0 BIOS that has a 640 x 480 mode of 256
colours. On an older card, load a VESA driver such as UNIVBE first.

1. Put SILVER.EXE and DOS32A.EXE in a folder, for example C:\SILVER.
2. Create a folder named DATA there, and copy the game's files into it:
   the silver folder (it holds LEVELS, CHARS, SPRITES, SOUND and INTRO) and
   FIXED.PAL.
3. Run SILVER.

For sound, a Sound Blaster 16 and the BLASTER variable, for example
   SET BLASTER=A220 I7 D1 H5 T6
Without them the game is silent. For the pointer, load a mouse driver.
Gamepads are not read. Saves and settings are in the SILVER folder next
to the program.

A few sounds and videos of the Steam release have names longer than DOS
allows. They play only where long names work (Windows 98's DOS window,
DOSBox-X with lfn=true). The CD's files all have short names.

In DOSBox-X, use memsize=64, machine=svga_s3, cycles=max and sbtype=sb16.
This version has been tried only in DOSBox-X, not on a real computer.

This program uses the DOS/32 Advanced DOS Extender (DOS32A.EXE).

Help and source code: https://github.com/xesf/silver
