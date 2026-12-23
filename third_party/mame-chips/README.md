The files in `emu/cores/*.c`, and `okiadpcm.h`, are MAME's sound chips in the form that libvgm gave them (git faa326b). Each
names its authors and is under the BSD-3-Clause licence, whose text is in `LICENSE`, except for the NES (`nes_apu.c`,
`nes_defs.h`), the VSU (`vsu.c`, from Mednafen) and the PWM (`pwm.c`, from Gens/GS), which are under the GPL, version 2 or
later, like ChipPlayer itself. `qsound.cpp` is written after MAME's `qsoundhle.cpp`. Changes are marked "ChipPlayer change".
The other headers are ChipPlayer's own: they stand in for the ones that the chips expect.
