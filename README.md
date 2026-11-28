# Rolling Rob — Game Boy Advance

A port of [Rolling Rob](https://vader.nl/rolling-rob.html) to the GBA, with the rules and levels of the SNES port
([rolling-rob-snes](https://github.com/advies-ruit/rolling-rob-snes)): its fixed-point game code in plain C, the
same random sequence and therefore the same levels, the same music and sound
effects.

    make            # out/RollingRob.gba
    make gfx        # regenerate gfx/ and src/assets.{s,h} from the art

Needs `arm-none-eabi-gcc` and `arm-none-eabi-binutils` (Homebrew), Python 3,
and for `make gfx` ffmpeg plus macOS (the logo is drawn with Arial Black via
Core Text, `tools/logo.swift`). The art comes from
the `art/` folder of the [rolling-rob](https://github.com/advies-ruit/rolling-rob)
repository (by default `../rolling-rob/art`).

![Title screen](docs/gba-titel.png)

**Play it in the browser:** https://advies-ruit.github.io/rolling-rob-gba/ (EmulatorJS with the mGBA core).

The ROM is on the [Releases](../../releases) page (`RollingRob.gba`). It runs
in mGBA and other GBA emulators; it has not been tested on real hardware yet.
A recording of the music: `docs/gba-geluid.mp3`.

## Controls

| GBA | |
| --- | --- |
| A | jump (twice in the air) |
| B | hold to charge a power launch, a tap jumps |
| D-pad | steer |
| Start | pause; in the pause L/R picks a level, Select restarts it, A plays the next track |
| Select | restart the level (on the title: next track) |

## How it works

- 1 pixel is 5 world units, so the 240 x 160 screen shows 1200 x 800 of the
  original's 1920 x 1080 world and the whole height fits in the 32-row map.
  The camera also keeps the ground under Rob in view while Rob stays in it.
- Mode 0: BG0 HUD, BG1 terrain (64-column ring; per tile column the rows
  the surface crosses get their own edge tiles, generated in IWRAM ARM code),
  BG2 the sky picture (parallax), BG3 the tractor beam (cut to a cone by
  window 0 from an HBlank DMA table, added on top by alpha blending).
- Rob is an affine sprite rotated by the hardware.
- Music and effects: Maxmod (16 kHz mixing). `music/*.it` are the SNES
  port's modules, `music/sfx/*.wav` its effects (rendered by the SNES port's
  `tools/sfx.py`). A track change fades out and in; Maxmod switches modules
  at once, so there is no silence while loading.
- `src/crt0.s` + `gba.ld`: start-up, IWRAM/EWRAM sections, the interrupt
  handler (vblank: Maxmod's `mmVBlank`).

## Testing

`tools/run.py ROM FRAMES ...` runs the ROM headless in the libretro mGBA
core that RetroArch ships (it has its own BIOS replacement): screenshots,
key presses, symbol watches (`diag`, `dbg`) and audio recording. With `--gf`
it passes the title screen by itself. `diag[5]` is the most scanlines a frame
took in the last 64 (of 228).

Mesen 2 runs GBA games too, but only with the original BIOS file
(`gba_bios.bin` in its Firmware folder).

The header's logo area is empty: emulators boot the ROM as it is; real
hardware needs it filled in (e.g. with `gbafix`, or a flash cart loader that
fixes headers).

## The play page

`web/index.html` with [EmulatorJS](https://emulatorjs.org) 4.2.3 (GPL-3.0) and
only the mGBA core, both from npm, and the ROM of the newest release
(checked against its `SHA256SUMS`): `tools/play-site.sh`, run by
`.github/workflows/pages.yml` for each release. EmulatorJS is not kept in
this repository; the site has its licence in `data/`.

## Credits

- Rolling Rob, the original game: [vader.nl](https://vader.nl/rolling-rob.html).

- Maxmod and mmutil by Mukunda Johnson (`vendor/`, from github.com/devkitPro,
  maxmod d8de6ab, mmutil 8b0792e;
  Maxmod's licence in `vendor/maxmod/maxmod_license.txt`, mmutil only runs at
  build time, see `vendor/mmutil/COPYING`).
- The 8x8 font is PVSnesLib's (`assets/PVSnesLib-LICENSE.txt`).

## Licence

The code in this repository: Mozilla Public License 2.0 (`LICENSE`).
