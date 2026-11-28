/* Obstacles, UFOs (saucers), mines, Julians, fireballs and checkpoints:
 * the generate/update/collide logic of the original, in fixed point, as in
 * the SNES port (there partly in 65816 assembly; here all C). Directions
 * use a 64x64 atan table instead of sqrt/division. */
#include "rr.h"

u8 n_obst, n_ufo, n_mine, n_jul, n_fb, n_cp;
s16 ob_x[MAX_OBST], ob_y[MAX_OBST];
s32 uf_x[MAX_UFO], uf_y[MAX_UFO];
s16 uf_vx[MAX_UFO], uf_vy[MAX_UFO], uf_bt[MAX_UFO];
s16 mi_x[MAX_MINE], mi_y[MAX_MINE];
s16 ju_x[MAX_JUL];
s32 ju_y[MAX_JUL], ju_g[MAX_JUL];
s16 ju_vy[MAX_JUL], ju_jt[MAX_JUL], ju_ft[MAX_JUL];
s32 fb_x[MAX_FB], fb_y[MAX_FB];
s16 fb_vx[MAX_FB], fb_vy[MAX_FB], fb_life[MAX_FB];
s16 cp_x[MAX_CP], cp_y[MAX_CP];
u8 cp_on[MAX_CP];
s8 last_cp;
u8 beam_on;
s8 beam_ufo;
s16 beam_prog;

u8 c_death, c_cphit, c_abduct;
s32 c_dx, c_dy;
u16 c_bump;

static const u8 lv_obst[LEVELS] = { 8, 10, 12, 14, 16, 18, 20, 22, 24, 26 };

static s16 u_x, u_y;

/* unit vector of (dx, dy) in 1/256: u_x, u_y */
static void unit(s32 dx, s32 dy)
{
    s32 ax, ay;
    u8 a;
    ax = dx < 0 ? -dx : dx;
    ay = dy < 0 ? -dy : dy;
    while(ax > 63 || ay > 63) {
        ax >>= 1;
        ay >>= 1;
    }
    a = dir_tab[(ay << 6) + ax];
    u_x = (s16)cos_tab[a];
    u_y = (s16)cos_tab[64 - a];
    if(dx < 0) u_x = -u_x;
    if(dy < 0) u_y = -u_y;
}

/* v * 0.98, symmetric, at least 1 towards zero (decays to 0 like the
 * float original) */
static s16 friction(s16 v)
{
    s16 a, d;
    if(v == 0) return 0;
    a = v < 0 ? -v : v;
    d = (a >> 6) + (a >> 8);
    if(d == 0) d = 1;
    a -= d;
    return v < 0 ? -a : a;
}

void entities_generate(u8 level)
{
    u8 i, cnt;
    u16 fin, sp;
    s16 x;
    fin = t_finish;
    cnt = lv_obst[level];
    n_obst = 0;
    for(i = 0; i < cnt; i++) {
        x = 400 + (s16)((u32)i * fin / cnt) + (s16)rnd(100);
        ob_x[n_obst] = x;
        ob_y[n_obst] = (s16)(height_at(FX(x)) >> 8) - 60;
        n_obst++;
    }
    cnt = lv_obst[level] / 2 + level * 2;
    n_ufo = 0;
    for(i = 0; i < cnt && n_ufo < MAX_UFO; i++) {
        uf_x[n_ufo] = FX(300 + (s32)rand16() * (fin - 300) / 65536);
        uf_y[n_ufo] = FX(150 + rnd(400));
        /* the first update clamps y to 100..500; a UFO at rest is skipped */
        if(uf_y[n_ufo] > FX(500)) uf_y[n_ufo] = FX(500);
        uf_vx[n_ufo] = 0;
        uf_vy[n_ufo] = 0;
        uf_bt[n_ufo] = rnd(300);
        n_ufo++;
    }
    cnt = level / 2 + 2;
    n_mine = 0;
    for(i = 0; i < cnt && n_mine < MAX_MINE; i++) {
        x = 600 + (s16)i * 500 + (s16)rnd(200);
        mi_x[n_mine] = x;
        mi_y[n_mine] = (s16)(height_at(FX(x)) >> 8) - 40;
        n_mine++;
    }
    n_jul = 0;
    n_fb = 0;
    if(level > 2) {
        cnt = level - 2;
        sp = fin / (cnt + 1);
        for(i = 0; i < cnt && n_jul < MAX_JUL; i++) {
            x = 800 + (s16)(sp * (i + 1)) + (s16)rnd(300) - 150;
            ju_x[n_jul] = x;
            ju_y[n_jul] = height_at(FX(x)) - FX(120);
            /* their ground: height(x + 50) - 120 (x never changes) */
            ju_g[n_jul] = height_at(FX(x + 50)) - FX(120);
            ju_vy[n_jul] = 0;
            ju_jt[n_jul] = rnd(120);
            ju_ft[n_jul] = rnd(90);
            n_jul++;
        }
    }
    n_cp = 0;
    last_cp = -1;
    if(level >= 9) {
        for(i = 0; i < 5; i++) {
            x = 1500 + (s16)((u32)(fin - 1500) * (i + 1) / 6);
            cp_x[n_cp] = x;
            cp_y[n_cp] = (s16)(height_at(FX(x)) >> 8) - 100;
            cp_on[n_cp] = 0;
            n_cp++;
        }
    }
    beam_on = 0;
    beam_ufo = -1;
    beam_prog = 0;
}

/* update_saucers(): hunting UFOs steer towards a point 150 above Rob at
 * 1.5 x 0.1 a frame, capped at 3; one that stays within 200 of it for 180
 * frames switches on the beam */
static void step_ufos(u8 hunting)
{
    u8 i;
    s32 dx, dy;
    s16 vx, vy;
    for(i = 0; i < n_ufo; i++) {
        vx = uf_vx[i];
        vy = uf_vy[i];
        if(hunting) {
            dx = (s16)((rx >> 8) - (uf_x[i] >> 8));
            dy = (s16)((ry >> 8) - (uf_y[i] >> 8) - 150);
            if(dx != 0 || dy != 0) {
                unit(dx, dy);
                vx += (u_x * 38) >> 8;
                vy += (u_y * 38) >> 8;
                if((s32)vx * vx + (s32)vy * vy > 589824) {
                    unit(vx, vy);
                    vx = u_x * 3;
                    vy = u_y * 3;
                }
            }
            if(!beam_on && dx > -200 && dx < 200 && dy > -200 && dy < 200 && dx * dx + dy * dy < 40000) {
                uf_bt[i]++;
                if(uf_bt[i] > 180) {
                    beam_on = 1;
                    beam_ufo = i;
                    beam_prog = 0;
                    uf_bt[i] = 0;
                }
            }
        }
        else if(vx == 0 && vy == 0) continue;
        uf_x[i] += vx;
        uf_y[i] += vy;
        uf_vx[i] = friction(vx);
        uf_vy[i] = friction(vy);
        if(uf_y[i] < FX(100)) uf_y[i] = FX(100);
        if(uf_y[i] > FX(500)) uf_y[i] = FX(500);
    }
}

static void spawn_volley(s16 x, s32 y)
{
    s8 k;
    u8 j;
    for(k = -1; k <= 1; k++) {
        if(n_fb >= MAX_FB) {
            /* recycle the oldest so the newest volley always shows */
            j = n_fb - 1;
            fb_x[0] = fb_x[j];
            fb_y[0] = fb_y[j];
            fb_vx[0] = fb_vx[j];
            fb_vy[0] = fb_vy[j];
            fb_life[0] = fb_life[j];
            n_fb--;
        }
        j = n_fb++;
        fb_x[j] = FX(x);
        fb_y[j] = y;
        fb_vx[j] = -2048 + k * 512;
        fb_vy[j] = -1280 + k * 384;
        fb_life[j] = 200;
    }
}

/* Julians jump every 120 frames and spit a volley of three every 90 */
static void step_juls(void)
{
    u8 i;
    s16 rel;
    for(i = 0; i < n_jul; i++) {
        ju_jt[i]++;
        if(ju_jt[i] >= 120 && ju_vy[i] == 0) {
            ju_vy[i] = -3840;
            ju_jt[i] = 0;
        }
        ju_vy[i] += 128;
        ju_y[i] += ju_vy[i];
        if(ju_y[i] >= ju_g[i]) {
            ju_y[i] = ju_g[i];
            ju_vy[i] = 0;
        }
        ju_ft[i]++;
        if(ju_ft[i] >= 90) {
            /* A volley that cannot reach Rob before it dies is skipped (it
             * would only fly off screen): Julians far ahead or behind. */
            rel = ju_x[i] - (s16)(rx >> 8);
            if(rel > -1500 && rel < 4000) {
                spawn_volley(ju_x[i], ju_y[i] + FX(40));
                sfx_spit(ju_x[i]);
            }
            ju_ft[i] = 0;
        }
    }
}

static void fb_remove(u8 i)
{
    u8 j;
    j = n_fb - 1;
    fb_x[i] = fb_x[j];
    fb_y[i] = fb_y[j];
    fb_vx[i] = fb_vx[j];
    fb_vy[i] = fb_vy[j];
    fb_life[i] = fb_life[j];
    n_fb--;
}

static void step_fbs(void)
{
    s8 i;
    for(i = (s8)n_fb - 1; i >= 0; i--) {
        fb_vy[i] += 77;
        fb_x[i] += fb_vx[i];
        fb_y[i] += fb_vy[i];
        fb_life[i]--;
        if(fb_y[i] > FX(1080) || fb_x[i] < FX(-100) || fb_life[i] <= 0) fb_remove(i);
    }
}

void entities_step(u8 started, u8 hunting)
{
    step_ufos(hunting);
    if(started) step_juls();
    step_fbs();
}

void entities_collide(void)
{
    s16 x, y, dx, dy, bw;
    s8 i;
    u8 j;
    c_death = DEATH_NONE;
    c_cphit = 0;
    c_abduct = 0;
    c_bump = 0;
    x = (s16)(rx >> 8);
    y = (s16)(ry >> 8);
    /* obstacles: bounce (rob's box against the 60x60 box) */
    for(j = 0; j < n_obst; j++) {
        dx = x - (ob_x[j] + 30);
        dy = y - (ob_y[j] + 30);
        if(dx > -60 && dx < 60 && dy > -60 && dy < 60 && (dx != 0 || dy != 0)) {
            unit(dx, dy);
            rvx = u_x * 8;
            rvy = u_y * 8 - 512;
            c_bump++;
        }
    }
    /* UFOs: bounce */
    for(j = 0; j < n_ufo; j++) {
        dx = x - (s16)(uf_x[j] >> 8);
        dy = y - (s16)(uf_y[j] >> 8);
        if(dx > -70 && dx < 70 && dy > -50 && dy < 50 && (dx != 0 || dy != 0)) {
            unit(dx, dy);
            rvx = u_x * 10;
            rvy = u_y * 10 - 768;
            c_bump++;
        }
    }
    /* fireballs: death */
    for(i = (s8)n_fb - 1; i >= 0; i--) {
        dx = x - (s16)(fb_x[i] >> 8);
        dy = y - (s16)(fb_y[i] >> 8);
        if(dx > -45 && dx < 45 && dy > -45 && dy < 45 && (s32)dx * dx + (s32)dy * dy < 2025) {
            c_dx = fb_x[i];
            c_dy = fb_y[i];
            fb_remove(i);
            c_death = DEATH_FIRE;
            return;
        }
    }
    /* Julians: death */
    for(j = 0; j < n_jul; j++) {
        dx = x - (ju_x[j] + 50);
        dy = y - ((s16)(ju_y[j] >> 8) + 60);
        if(dx > -80 && dx < 80 && dy > -80 && dy < 80 && (s32)dx * dx + (s32)dy * dy < 6400) {
            c_death = DEATH_JULIAN;
            return;
        }
    }
    /* mines: death */
    for(j = 0; j < n_mine; j++) {
        dx = x - mi_x[j];
        dy = y - mi_y[j];
        if(dx > -50 && dx < 50 && dy > -50 && dy < 50 && (s32)dx * dx + (s32)dy * dy < 2500) {
            c_death = DEATH_MINE;
            c_dx = FX(mi_x[j]);
            c_dy = FX(mi_y[j]);
            return;
        }
    }
    /* checkpoints */
    for(j = 0; j < n_cp; j++) {
        if(!cp_on[j] && x - 30 < cp_x[j] + 60 && x + 30 > cp_x[j] && y - 30 < cp_y[j] + 100 && y + 30 > cp_y[j]) {
            cp_on[j] = 1;
            last_cp = j;
            c_cphit = 1;
        }
    }
    /* tractor beam */
    if(beam_on && beam_ufo >= 0) {
        s16 bx, by;
        bx = (s16)(uf_x[beam_ufo] >> 8);
        by = (s16)(uf_y[beam_ufo] >> 8);
        bw = (100 + beam_prog) >> 1;
        if(x > bx - bw && x < bx + bw && y > by + 20 && y < by + 300) {
            rvx -= (s16)(((s32)rvx * 38) >> 8);
            rvy -= (s16)(((s32)rvy * 26) >> 8);
            rx += ((FX(bx) - rx) * 5) >> 8;
            beam_prog++;
            if(beam_prog >= 180) {
                rx = (x - 2000 > 200) ? FX(x - 2000) : FX(200);
                ry = FX(150);
                rvx = 0;
                rvy = 0;
                beam_on = 0;
                beam_ufo = -1;
                beam_prog = 0;
                c_abduct = 1;
            }
        }
        else {
            beam_on = 0;
            beam_ufo = -1;
            beam_prog = 0;
        }
    }
}
