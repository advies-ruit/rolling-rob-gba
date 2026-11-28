/* Rolling Rob for the GBA: shared declarations.
 *
 * World units are the original's 1920x1080 canvas units. Positions are
 * fixed point with 8 fraction bits (s32, "fx"), velocities too (s16), as in
 * the SNES port. One GBA pixel is 5 world units (the whole 1080 high world
 * is 216 px, the 240 x 160 screen shows 1200 x 800 of it), so screen
 * px = W2P(fx >> 8).
 */
#ifndef RR_H
#define RR_H
#include "gba.h"

#define FX(v) ((s32)(v) << 8)
#define W2P(w) ((s32)((w) * 52429) >> 18)   /* world / 5, |w| < 40000 */
#define LEVELS 10
#define MAXPTS 430
#define MAXCOLS 6400          /* pixel columns of the longest level (/5) */
#define VIEW_W 1200
#define VIEW_H 800
#define CAM_MAXY 280          /* 1080 - VIEW_H */

#define MAX_OBST 26
#define MAX_UFO 31
#define MAX_MINE 6
#define MAX_JUL 7
#define MAX_FB 48
#define MAX_CP 5
#define MAX_FW 48

/* controls (the SNES port's B = jump, A/Y = charge) */
#define K_JUMP KEY_A
#define K_CHARGE KEY_B

/* terrain */
extern u16 t_px[MAXPTS], t_py[MAXPTS];
extern s16 t_sl[MAXPTS];
extern u16 t_n, t_finish;     /* finish line, world units */
extern u8 colh[MAXCOLS];      /* surface per pixel column, world y / 5 */
extern u16 t_cols;
void terrain_generate(u8 level);
s32 height_at(s32 xfx);       /* fx */
extern s16 h_sl;              /* slope (8.8) at the last height_at() */

/* random */
extern u16 rng;
u16 rand16(void);
u16 rnd(u16 n);

/* entities (structure of arrays) */
extern u8 n_obst, n_ufo, n_mine, n_jul, n_fb, n_cp;
extern s16 ob_x[MAX_OBST], ob_y[MAX_OBST];
extern s32 uf_x[MAX_UFO], uf_y[MAX_UFO];
extern s16 uf_vx[MAX_UFO], uf_vy[MAX_UFO], uf_bt[MAX_UFO];
extern s16 mi_x[MAX_MINE], mi_y[MAX_MINE];
extern s16 ju_x[MAX_JUL];
extern s32 ju_y[MAX_JUL];
extern s16 ju_vy[MAX_JUL], ju_jt[MAX_JUL], ju_ft[MAX_JUL];
extern s32 fb_x[MAX_FB], fb_y[MAX_FB];
extern s16 fb_vx[MAX_FB], fb_vy[MAX_FB], fb_life[MAX_FB];
extern s16 cp_x[MAX_CP], cp_y[MAX_CP];
extern u8 cp_on[MAX_CP];
extern s8 last_cp;
extern u8 beam_on;
extern s8 beam_ufo;
extern s16 beam_prog;
void entities_generate(u8 level);
void entities_step(u8 started, u8 hunting);

/* rob */
extern s32 rx, ry;
extern s16 rvx, rvy;
extern u16 rrot;
extern u8 jumps, onground;

/* collision result */
#define DEATH_NONE 0
#define DEATH_MINE 1
#define DEATH_JULIAN 2
#define DEATH_FIRE 3
extern u8 c_death, c_cphit, c_abduct;
extern s32 c_dx, c_dy;
extern u16 c_bump;            /* bounced off a monster or saucer (sfx) */
void entities_collide(void);

/* game */
extern u8 level, started, over, won, paused;
extern s32 camx, camy;
extern u16 dist_m, goal_m;
extern u16 frame, level_steps;
extern u8 t_sub, t_ten;
extern u16 t_sec;
extern const char *msg;
extern u8 msg_dirty;
extern u8 charging_on;
extern u16 charge_frames;
extern u8 expl_n;
extern s32 ex_x[12], ex_y[12];
extern s16 ex_vx[12], ex_vy[12], ex_life[12];
extern u8 conf_n;
extern s16 cf_x[24], cf_y[24], cf_vx[24], cf_vy[24];
extern u8 cf_col[24];
extern u8 fw_n;
extern s32 fw_x[MAX_FW], fw_y[MAX_FW];
extern s16 fw_vx[MAX_FW], fw_vy[MAX_FW], fw_life[MAX_FW];
extern u8 fw_col[MAX_FW];
void game_init(void);
void game_goto_level(u8 l);
void game_load_level(u8 l);
extern u8 lv_next, cam_snap, cam_jump;
void game_reset_level(void);
void game_frame(u16 pad);
extern u8 level_changed;

/* sound effects (sfx.c) */
void sfx_init(void);
void sfx_frame(void);
void sfx_reset(void);
void sfx_jump(u8 n);
void sfx_launch(u16 power);
void sfx_land(s16 vy);
void sfx_boom(s32 xfx);
void sfx_spit(s16 x);
void sfx_checkpoint(void);
void sfx_win(void);
void sfx_fall(void);
void sfx_burst(s16 x);

/* tables */
extern const u8 dir_tab[4096];   /* atan of (y,x) in 0..64 per quadrant, 64x64 */
extern const u16 cos_tab[65];    /* cos(a * 90deg / 64) * 256 */
#endif
