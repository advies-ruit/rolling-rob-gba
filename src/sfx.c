/* Sound effects: the sounds of the 3D version (three/sfx.js), rendered to
 * samples by tools/sfx.py and played by Maxmod next to the music. The
 * SNES port played one effect at a time; Maxmod mixes several, so here only
 * the beam hum is tracked (it stops when the beam ends). The game calls
 * sfx_* where the original's sfx.js sees the change; nothing here touches
 * the game state or the random numbers. */
#include "rr.h"
#include <maxmod.h>
#include "soundbank.h"

/* per effect (the soundbank's SFX_* order is alphabetical, so a table by
 * name): volume 0..15 (tools/sfx.py), the sample's own rate in 4 kHz steps
 * (spcEffect pitch on the SNES) */
enum { E_JUMP, E_LAUNCH, E_LAND, E_BOING, E_BOOM, E_SPIT, E_CP, E_WIN, E_BURST, E_FALL, E_BEAM, E_DROP, E_CHARGE, E_N };
static const u16 e_id[E_N] = {SFX_JUMP, SFX_LAUNCH, SFX_LAND, SFX_BOING, SFX_BOOM, SFX_SPIT, SFX_CHECKPOINT,
                              SFX_WIN, SFX_BURST, SFX_FALL, SFX_BEAM, SFX_BEAMDROP, SFX_CHARGE};
static const u8 e_vol[E_N] = {5, 6, 11, 6, 15, 5, 5, 5, 8, 5, 5, 5, 3};
static const u8 e_rate[E_N] = {2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 2, 4};

static u8 prev_beam, prev_bump, charge_t;
static u16 t, last_boing, last_boom;
static mm_sfxhand beam_h;

void sfx_init(void)
{
    t = 0;
    prev_beam = 0;
    prev_bump = 0;
    charge_t = 0;
    last_boing = 0;
    last_boom = 0;
    beam_h = 0;
}

/* pan 0..255 from a world x, like panOf() in sfx.js: -0.9..0.9 over the view */
static u8 pan_of(s32 xfx)
{
    s32 d;
    d = ((xfx - camx) >> 8) - VIEW_W / 2;
    if(d < -660) d = -660;
    if(d > 660) d = 660;
    return (u8)(128 + d * 115 / 660);
}

/* pitch in 4 kHz steps like spcEffect (the sample's own is e_rate) */
static mm_sfxhand play(u8 e, u8 pitch, u8 vol, u8 pan)
{
    mm_sound_effect s;
    if(vol > 15) vol = 15;
    s.id = e_id[e];
    s.rate = (u16)(1024 * pitch / e_rate[e]);
    s.handle = 0;
    s.volume = vol * 17;
    s.panning = pan;
    return mmEffectEx(&s);
}

void sfx_jump(u8 n)
{
    play(E_JUMP, n > 1 ? 3 : 2, e_vol[E_JUMP], 128);   /* jump 2 a fifth up */
}

void sfx_launch(u16 power)
{
    /* 0.25 + 0.25 p of the full power's loudness */
    play(E_LAUNCH, 2, 3 + (u8)(power * 3 >> 8), 128);
}

void sfx_land(s16 vy)
{
    /* k = (vy - 2.5) / 14 px a frame, loudness 0.25 + 0.5 k of 0.75 */
    s16 k;
    k = vy - 640;
    if(k > 3584) k = 3584;
    play(E_LAND, 2, 4 + (u8)((u16)k >> 9), 128);
}

void sfx_boom(s32 xfx)
{
    if(t == last_boom) return;   /* Rob and the mine: one bang */
    last_boom = t;
    play(E_BOOM, 2, e_vol[E_BOOM], pan_of(xfx));
}

void sfx_spit(s16 x)
{
    s16 d;
    d = x - (s16)(camx >> 8) - VIEW_W / 2;
    if(d > -800 && d < 800) play(E_SPIT, 2, e_vol[E_SPIT], pan_of(FX(x)));
}

void sfx_checkpoint(void) { play(E_CP, 2, e_vol[E_CP], 128); }
void sfx_win(void) { play(E_WIN, 2, e_vol[E_WIN], 128); }
void sfx_fall(void) { play(E_FALL, 1, e_vol[E_FALL], 128); }
void sfx_burst(s16 x) { play(E_BURST, 2, e_vol[E_BURST], pan_of(FX(x))); }

static void beam_stop(void)
{
    if(beam_h) {
        mmEffectCancel(beam_h);
        beam_h = 0;
    }
}

/* a reset or a new level: the beam hum stops */
void sfx_reset(void)
{
    beam_stop();
    prev_beam = 0;
    prev_bump = 0;
    charge_t = 0;
}

/* once per frame after game_frame(): what sfx.js frame() compares */
void sfx_frame(void)
{
    u8 p, every;
    t++;
    /* monsters and saucers: one boing per bump, at most every 36 frames */
    if(c_bump && !prev_bump && (u16)(t - last_boing) > 36) {
        last_boing = t;
        play(E_BOING, 2, e_vol[E_BOING], pan_of(rx));
    }
    prev_bump = c_bump ? 1 : 0;
    if(beam_on && !prev_beam && beam_ufo >= 0) {
        beam_stop();
        beam_h = play(E_BEAM, 1, e_vol[E_BEAM], pan_of(uf_x[beam_ufo]));
    }
    if(!beam_on && prev_beam) {
        beam_stop();
        if(!over) play(E_DROP, 2, e_vol[E_DROP], 128);
    }
    prev_beam = beam_on;
    /* charging: ticks that come faster and higher (300..1200 Hz) */
    if(charging_on && !over) {
        every = charge_frames >= 27 ? 3 : 12 - (u8)(charge_frames / 3);
        if(++charge_t >= every) {
            charge_t = 0;
            p = charge_frames >= 30 ? 6 : (u8)(charge_frames / 5);
            play(E_CHARGE, 2 + p, 3 + (p >> 2), 128);
        }
    }
    else charge_t = 0;
}
