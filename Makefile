# Rolling Rob for the GBA. Needs arm-none-eabi-gcc (Homebrew), Python 3 and,
# for the art (make gfx), ffmpeg and macOS (the logo's font).
#   make          out/RollingRob.gba
#   make gfx      regenerate gfx/ and src/assets.{s,h} from the art
CC = arm-none-eabi-gcc
OBJCOPY = arm-none-eabi-objcopy
ARCH = -mcpu=arm7tdmi -mtune=arm7tdmi -mthumb -mthumb-interwork
CFLAGS = $(ARCH) -O2 -Wall -Wno-char-subscripts -ffreestanding -fno-strict-aliasing \
         -Isrc -Ibuild/gen -Ivendor/maxmod/include
LDFLAGS = $(ARCH) -nostartfiles -nostdlib -T gba.ld -Wl,--no-warn-rwx-segments -Wl,-Map,build/RollingRob.map

SRC = src/main.c src/game.c src/entities.c src/terrain.c src/sfx.c src/tables.c src/libc.c
MUSIC = music/arcade_dash.it music/arcade_dash_2.it music/arcade_dash_3.it music/arcade_dash_4.it \
        music/arcade_dash_video.it music/arcade_rush.it
SFX = $(wildcard music/sfx/*.wav)
MM_SRC = vendor/maxmod/source/mm_effect.s vendor/maxmod/source/mm_main.s vendor/maxmod/source/mm_mas.s \
         vendor/maxmod/source/mm_mas_arm.s vendor/maxmod/source_gba/mm_init_default.s \
         vendor/maxmod/source_gba/mm_main_gba.s vendor/maxmod/source_gba/mm_mixer_gba.s
OBJ = build/crt0.o $(SRC:src/%.c=build/%.o) build/assets.o build/soundbank.o
MM_OBJ = $(MM_SRC:vendor/maxmod/%.s=build/mm/%.o)

all: out/RollingRob.gba

out/RollingRob.gba: build/RollingRob.elf tools/romfix.py
	@mkdir -p out
	$(OBJCOPY) -O binary $< $@
	python3 -I tools/romfix.py $@
	cp build/RollingRob.elf out/RollingRob.elf

build/RollingRob.elf: $(OBJ) build/libmm.a gba.ld
	$(CC) $(LDFLAGS) $(OBJ) build/libmm.a -lgcc -o $@

build/%.o: src/%.c src/rr.h src/gba.h src/assets.h build/gen/soundbank.h
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

build/crt0.o: src/crt0.s
	@mkdir -p build
	$(CC) $(ARCH) -c $< -o $@

build/assets.o: src/assets.s $(wildcard gfx/*.bin)
	$(CC) $(ARCH) -I. -c $< -o $@

build/gen/soundbank.bin build/gen/soundbank.h: $(MUSIC) $(SFX) tools/bin/mmutil
	@mkdir -p build/gen
	tools/bin/mmutil $(MUSIC) $(SFX) -obuild/gen/soundbank.bin -hbuild/gen/soundbank.h

build/soundbank.o: build/gen/soundbank.bin
	printf '    .section .rodata\n    .align 4\n    .global soundbank_bin\nsoundbank_bin:\n    .incbin "build/gen/soundbank.bin"\n' > build/soundbank.s
	$(CC) $(ARCH) -c build/soundbank.s -o $@

tools/bin/mmutil: $(wildcard vendor/mmutil/source/*.c)
	@mkdir -p tools/bin
	cc -O2 -w -DPACKAGE_VERSION='"1.10"' -o $@ vendor/mmutil/source/*.c -lm

build/mm/%.o: vendor/maxmod/%.s
	@mkdir -p $(dir $@)
	$(CC) -x assembler-with-cpp $(ARCH) -DSYS_GBA -Ivendor/maxmod/asm_include -Ivendor/maxmod/include -c $< -o $@

build/libmm.a: $(MM_OBJ)
	arm-none-eabi-ar rcs $@ $^

gfx:
	python3 -I tools/conv.py

clean:
	rm -rf build out

.PHONY: all gfx clean
