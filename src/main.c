/* Rolling Rob for the GBA: video, terrain streaming, sprites, HUD, title,
 * level card and music. The game itself (game.c, entities.c, terrain.c)
 * is the SNES port's, in C.
 *
 * Mode 0, four backgrounds:
 *   BG0 HUD (font, logo)   char block 1, map SB14     priority 0
 *   BG1 terrain            char block 0, map SB12-13  priority 1 (64x32)
 *   BG2 sky                char block 2, map SB30-31  priority 3 (64x32)
 *   BG3 tractor beam       char block 1, map SB15     priority 1, blended
 * Char block 0: tile 0 empty, 1..16 the ground texture, then SLOTS columns
 * of SLOT_TILES edge tiles. Char block 1: 0 empty, 1..96 font, logo from
 * LOGO_BASE, beam tiles from BEAM_BASE. BG palettes: 0..3 HUD text (white,
 * gold, green, red), 4..11 sky, 12 ground, 13 beam, 14 logo.
 * Terrain map rows are world pixel rows 8r (the world is 216 px high).
 */
#include "rr.h"
#include "assets.h"
#include <maxmod.h>
#include "soundbank.h"

#define SLOTS 36
#define SLOT_TILES 12
#define EDGE_BASE 17
#define TEX_PAL 12
#define BEAM_PAL 13
#define LOGO_PAL 14
#define LOGO_BASE 97
#define BEAM_BASE 240
#define SB_TERRAIN 12
#define SB_HUD 14
#define SB_BEAM 15
#define SB_SKY 30

volatile u32 vblank_count;
extern const u8 soundbank_bin[];

/* for the test runner (tools/run.py): magic (0x5252 playing, 0x5454 the
 * title), level, rob x, rob y, state, most scanlines a frame took in the
 * last 64, distance, frame */
volatile s16 diag[8] EWRAM_BSS;
volatile s16 dbg[8] EWRAM_BSS;       /* free for debugging */
s16 prof_max EWRAM_BSS;

static s16 camx_px, camy_px;

/* ---------------- music ----------------
 * The original's six tracks (music.js plays them as a shuffled playlist).
 * Level n plays track (n + skip) mod 6, so the title's track goes on into
 * level 1 and every next level has the next one; Select on the title or A
 * in the pause skips a track. Maxmod switches modules at once, so a change
 * fades the old one out and the new one in. */
#define TRACKS 6
static const char *const track_names[TRACKS] = {
    "ARCADE DASH", "ARCADE DASH 2", "ARCADE DASH 3", "ARCADE DASH 4", "ARCADE DASH (VIDEO)", "ARCADE RUSH",
};
static const u16 track_mod[TRACKS] = {MOD_ARCADE_DASH, MOD_ARCADE_DASH_2, MOD_ARCADE_DASH_3,
                                      MOD_ARCADE_DASH_4, MOD_ARCADE_DASH_VIDEO, MOD_ARCADE_RUSH};
static u8 track, music_skip, m_next, m_state;
static s16 m_vol, m_out, m_in;     /* volume 0..1024, steps per frame */

static u8 music_track_for(u8 l) { return (u8)((l + music_skip) % TRACKS); }

/* fade the current track out (out per frame), then start n and fade it in */
static void music_change(u8 n, s16 out, s16 in)
{
    m_next = n;
    m_out = out;
    m_in = in;
    m_state = 1;
}

static void music_frame(void)
{
    if(m_state == 1) {
        m_vol -= m_out;
        if(m_vol <= 0) {
            m_vol = 0;
            mmStop();
            track = m_next;
            mmStart(track_mod[track], MM_PLAY_LOOP);
            m_state = 2;
        }
        mmSetModuleVolume(m_vol);
    }
    else if(m_state == 2) {
        m_vol += m_in;
        if(m_vol >= 1024) {
            m_vol = 1024;
            m_state = 0;
        }
        mmSetModuleVolume(m_vol);
    }
}

static void music_next(void)
{
    music_skip = (music_skip + 1) % TRACKS;
    music_change(music_track_for(level), 48, 24);
}

/* ---------------- fades ----------------
 * brightness 0 (black) .. 16, through BLDY; written in vblank */
static u8 bright, fade_in, fade_ct;

/* ---------------- tractor beam ----------------
 * BG3 holds a cone of cyan rows (BEAM_BASE tiles, fading downwards),
 * window 0 cuts it to the cone per scanline (WIN0H from an HBlank DMA
 * table) and it is added onto what is below (alpha 16/16). */
static u16 bm_tab[2][161];
static u8 bm_cur, bm_on, bm_top, bm_bot;
static s16 bm_vofs;

static void beam_build(void)
{
    s16 cx, top, l, hw, a, b;
    u16 *t;
    s32 spread;
    if(!(beam_on && beam_ufo >= 0)) {
        bm_on = 0;
        return;
    }
    t = bm_tab[bm_cur ^ 1];
    cx = (s16)W2P(uf_x[beam_ufo] >> 8) - camx_px;
    top = (s16)W2P((uf_y[beam_ufo] >> 8) + 20) - camy_px;
    /* half width 20 world units at the top, (100 + prog) / 2 at the
     * bottom 280 below (the collision box's width) */
    spread = 30 + (beam_prog >> 1);
    for(l = 0; l < 161; l++) {
        a = b = 0;
        if(l >= top && l < top + 56) {
            hw = (s16)(4 + spread * (l - top) / 280);
            a = cx - hw;
            b = cx + hw;
            if(a < 0) a = 0;
            if(b > 240) b = 240;
            if(a >= b) a = b = 0;
        }
        t[l] = (u16)((a << 8) | b);
    }
    bm_top = top < 0 ? 0 : top > 160 ? 160 : top;
    bm_bot = top + 56 < 0 ? 0 : top + 56 > 160 ? 160 : top + 56;
    bm_vofs = (s16)(-top) & 255;
    bm_on = 2;   /* a new table to show */
}

/* vblank: the window, BG3 and the blend for this frame */
static void video_regs(void)
{
    u16 dc;
    REG_DMA0CNT = 0;
    dc = REG_DISPCNT & ~(DCNT_BG(3) | DCNT_WIN0);
    if(bm_on && bright >= 16) {
        if(bm_on == 2) {
            bm_cur ^= 1;
            bm_on = 1;
        }
        REG_BGVOFS(3) = bm_vofs;
        REG_BGHOFS(3) = 0;
        REG_WIN0V = (bm_top << 8) | bm_bot;
        REG_WININ = 0x3F;
        REG_WINOUT = 0x17;
        REG_BLDCNT = 0x0008 | 0x0040 | 0x3600;   /* BG3 onto BG1, BG2, OBJ, backdrop */
        REG_BLDALPHA = 16 | (16 << 8);
        REG_WIN0H = bm_tab[bm_cur][0];
        REG_DMA0SAD = (u32)&bm_tab[bm_cur][1];
        REG_DMA0DAD = (u32)&REG_WIN0H;
        REG_DMA0CNT = 1 | 0xA2400000;   /* HBlank, repeat, fixed destination */
        dc |= DCNT_BG(3) | DCNT_WIN0;
    }
    else if(bright < 16) {
        REG_BLDCNT = 0x00FF;            /* everything darker */
        REG_BLDY = 16 - bright;
    }
    else REG_BLDCNT = 0;
    REG_DISPCNT = dc;
}

static void bright_set(u8 b)
{
    bright = b;
    if(bright < 16) {
        REG_BLDCNT = 0x00FF;
        REG_BLDY = 16 - bright;
    }
}

static void frame_wait(void)
{
    vblank_wait();
    video_regs();
    mmFrame();
    music_frame();
}

static void fade_out(void)
{
    while(bright) {
        frame_wait();
        bright_set(bright > 2 ? bright - 2 : 0);
    }
}

static void fade_up(void)
{
    while(bright < 16) {
        frame_wait();
        bright_set(bright + 1);
    }
}

/* ---------------- terrain ---------------- */

static u8 tex[32 * 32];        /* ground texture, colour per pixel */
static s16 gen_lo, gen_hi;     /* generated tile columns [lo, hi) */

static void tex_init(const u8 *tiles)
{
    u16 x, y;
    u8 b;
    for(y = 0; y < 32; y++)
        for(x = 0; x < 32; x++) {
            b = tiles[((y >> 3) * 4 + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1)];
            tex[y * 32 + x] = (x & 1) ? b >> 4 : b & 15;
        }
}

/* tile column c: the rows the surface crosses get edge tiles of their own
 * (slot c mod SLOTS), above is empty, below the texture */
IWRAM_CODE static void gen_column(s16 c)
{
    u8 s[8], k, smin, smax;
    s16 r, r0, r1, p, y, x0, d;
    u16 tb, mx, ent;
    u32 row, *dst;
    volatile u16 *map;
    x0 = c * 8;
    smin = 255;
    smax = 0;
    for(k = 0; k < 8; k++) {
        p = x0 + k;
        s[k] = p < MAXCOLS ? colh[p] : colh[MAXCOLS - 1];
        if(s[k] < smin) smin = s[k];
        if(s[k] > smax) smax = s[k];
    }
    r0 = smin >> 3;
    r1 = (smax + 2) >> 3;
    if(r1 > 31) r1 = 31;
    if(r1 - r0 >= SLOT_TILES) r1 = r0 + SLOT_TILES - 1;
    tb = EDGE_BASE + (c % SLOTS) * SLOT_TILES;
    dst = (u32 *)(0x06000000 + tb * 32);
    for(r = r0; r <= r1; r++) {
        for(y = 0; y < 8; y++) {
            p = r * 8 + y;
            row = 0;
            for(k = 0; k < 8; k++) {
                d = p - s[k];
                if(d >= 0) row |= (u32)(d < 3 ? 13 + d : tex[((p & 31) << 5) + ((x0 + k) & 31)]) << (k * 4);
            }
            *dst++ = row;
        }
    }
    mx = c & 63;
    map = (volatile u16 *)SCREEN_BASE(SB_TERRAIN + (mx >> 5)) + (mx & 31);
    for(r = 0; r < 32; r++) {
        if(r < r0) ent = 0;
        else if(r <= r1) ent = (tb + r - r0) | (TEX_PAL << 12);
        else ent = (1 + ((r & 3) << 2) + (c & 3)) | (TEX_PAL << 12);
        map[r << 5] = ent;
    }
}

static void redraw_terrain(void)
{
    s16 c;
    gen_lo = camx_px >> 3;
    gen_hi = gen_lo + 32;
    for(c = gen_lo; c < gen_hi; c++) gen_column(c);
}

/* keeps the visible columns (and one ahead) generated, at most 4 a frame */
static void stream_terrain(void)
{
    s16 left, right;
    u8 n;
    left = camx_px >> 3;
    right = (camx_px + 239) >> 3;
    if(left > gen_hi + 4 || right < gen_lo - 4) {
        redraw_terrain();
        return;
    }
    n = 0;
    while(n < 4 && gen_hi <= right + 1) {
        gen_column(gen_hi++);
        if(gen_hi - gen_lo > SLOTS) gen_lo = gen_hi - SLOTS;
        n++;
    }
    while(n < 4 && gen_lo > left && gen_lo > 0) {
        gen_column(--gen_lo);
        if(gen_hi - gen_lo > SLOTS) gen_hi = gen_lo + SLOTS;
        n++;
    }
}

/* ---------------- HUD ---------------- */

#define HUD ((volatile u16 *)SCREEN_BASE(SB_HUD))

static void hud_clear_row(u8 r)
{
    u8 i;
    for(i = 0; i < 32; i++) HUD[(r << 5) + i] = 0;
}

static void hud_clear(void)
{
    u8 r;
    for(r = 0; r < 20; r++) hud_clear_row(r);
}

static void hud_text(u8 x, u8 y, const char *s, u8 pal)
{
    volatile u16 *h;
    char ch;
    h = HUD + (y << 5) + x;
    while(*s && x < 30) {
        ch = *s++;
        *h++ = (u16)(1 + (ch - 32)) | (pal << 12);
        x++;
    }
}

static u8 slen(const char *s)
{
    u8 n;
    n = 0;
    while(s[n]) n++;
    return n;
}

static void hud_center(u8 y, const char *t, u8 pal)
{
    hud_text((30 - slen(t)) >> 1, y, t, pal);
}

static char numbuf[8];
static char *utoa(u16 v)
{
    char *p;
    p = numbuf + 7;
    *p = 0;
    do {
        *--p = '0' + v % 10;
        v /= 10;
    } while(v);
    return p;
}

static const char *const lv_names[LEVELS] = {
    "BEGINNER'S HILL", "ROCKY RIDGE", "STEEP SLOPE", "BOULDER BOULEVARD", "DANGER DROP",
    "EXTREME EDGE", "MEGA MOUNTAIN", "INSANE INCLINE", "DEATH DESCENT", "ULTIMATE CHALLENGE",
};

static void hud_title(void)
{
    hud_clear_row(0);
    hud_text(1, 0, utoa(level + 1), 1);
    hud_text(level + 1 >= 10 ? 4 : 3, 0, lv_names[level], 0);
}

static u16 last_dist, last_sec;
static u8 last_ten, last_charge, last_paused;

/* row 1: "dist/goalM" on the left, "sec.tenths" on the right */
static void hud_stats(void)
{
    char buf[16];
    u8 i, n;
    char *p;
    if(dist_m != last_dist) {
        last_dist = dist_m;
        n = 0;
        for(p = utoa(dist_m); *p; p++) buf[n++] = *p;
        buf[n++] = '/';
        for(p = utoa(goal_m); *p; p++) buf[n++] = *p;
        buf[n++] = 'M';
        while(n < 14) buf[n++] = ' ';
        buf[n] = 0;
        hud_text(1, 1, buf, 0);
    }
    if(t_sec != last_sec || t_ten != last_ten) {
        last_sec = t_sec;
        last_ten = t_ten;
        p = utoa(t_sec);
        n = 0;
        for(i = slen(p); i < 5; i++) buf[n++] = ' ';
        while(*p) buf[n++] = *p++;
        buf[n++] = '.';
        buf[n++] = '0' + t_ten;
        buf[n++] = 's';
        buf[n] = 0;
        hud_text(29 - n, 1, buf, 0);
    }
}

static void hud_stats_reset(void)
{
    hud_clear_row(1);
    last_dist = 0xFFFF;
    last_sec = 0xFFFF;
    last_ten = 0xFF;
    hud_stats();
}

/* the message: wrapped at 28 columns on a space, centred, rows 3..5 */
static void hud_message(void)
{
    const char *p, *e, *brk;
    u8 row, n;
    char line[30];
    for(row = 3; row < 6; row++) hud_clear_row(row);
    if(!msg) return;
    p = msg;
    for(row = 3; row < 6 && *p; row++) {
        e = p;
        brk = 0;
        while(*e && e - p < 28) {
            if(*e == ' ') brk = e;
            e++;
        }
        if(*e && brk) e = brk;
        n = 0;
        while(p < e) {
            line[n] = *p++;
            if(line[n] >= 'a' && line[n] <= 'z') line[n] -= 32;
            n++;
        }
        line[n] = 0;
        while(*p == ' ') p++;
        hud_center(row, line, won ? 1 : 0);
    }
}

static void hud_charge(void)
{
    u8 v, i;
    v = charging_on ? (charge_frames >= 29 ? 10 : (u8)(charge_frames * 10 / 29)) : 0xFE;
    if(v == last_charge) return;
    last_charge = v;
    hud_clear_row(18);
    if(v == 0xFE) return;
    hud_text(7, 18, "POWER", 1);
    for(i = 0; i < 10; i++) hud_text(13 + i, 18, i < v ? "#" : "-", i < v ? 2 : 0);
}

static void hud_music(u8 y, const char *key)
{
    const char *p;
    u8 n, k, x;
    p = track_names[m_state == 1 ? m_next : track];
    n = slen(p);
    k = slen(key);
    x = (u8)((30 - (k + 1 + n)) >> 1);
    hud_clear_row(y);
    hud_text(x, y, key, 1);
    hud_text(x + k + 1, y, p, 0);
}

static void hud_pause(void)
{
    if(paused == last_paused) return;
    last_paused = paused;
    hud_clear_row(8);
    hud_clear_row(10);
    hud_clear_row(12);
    if(paused) {
        hud_center(8, "PAUSE", 1);
        hud_center(10, "L/R LEVEL  SELECT RESTART", 0);
        hud_music(12, "A MUSIC");
    }
}

/* ---------------- sprites ---------------- */

static u16 oam[128 * 4];
static u8 oam_n;

#define SQ 0x0000
#define WIDE 0x4000
#define TALL 0x8000
#define SZ8 0x0000
#define SZ16 0x4000
#define SZ32 0x8000

static void spr(s16 x, s16 y, u16 shape, u16 size, u16 tile, u8 pal)
{
    u16 *o;
    if(oam_n >= 128 || x <= -32 || x >= 240 || y <= -32 || y >= 160) return;
    o = oam + oam_n * 4;
    o[0] = (y & 255) | shape;
    o[1] = (x & 511) | size;
    o[2] = tile | (1 << 10) | (pal << 12);
    oam_n++;
}

static s16 sx(s32 xfx) { return (s16)W2P(xfx >> 8) - camx_px; }
static s16 sy(s32 yfx) { return (s16)W2P(yfx >> 8) - camy_px; }
static s16 wx(s16 x) { return (s16)W2P(x) - camx_px; }
static s16 wy(s16 y) { return (s16)W2P(y) - camy_px; }

/* sin of a turn in 1/256 (cos_tab holds a quarter in 64 steps), 8.8 */
static s16 sin256(u8 a)
{
    u8 q, i;
    s16 v;
    q = a >> 6;
    i = a & 63;
    v = (q & 1) ? cos_tab[i] : cos_tab[64 - i];
    return q & 2 ? -v : v;
}

static void draw_sprites(void)
{
    u8 i, a;
    s16 x, y, s, c;
    oam_n = 0;
    /* Rob: rotated by the hardware (affine matrix 0) */
    if(!over || expl_n || won) {
        x = sx(rx) - 8;
        y = sy(ry) - 8;
        if(x > -16 && x < 240 && y > -16 && y < 160) {
            a = (u8)(rrot >> 8);
            s = sin256(a);
            c = sin256(a + 64);
            oam[3] = c;
            oam[7] = s;
            oam[11] = -s;
            oam[15] = c;
            oam[0] = (y & 255) | 0x0100;
            oam[1] = (x & 511) | SZ16;
            oam[2] = OBJ_ROB | (0 << 10) | (0 << 12);   /* over the HUD text */
            oam_n = 1;
        }
    }
    /* explosions: smaller as they burn out */
    for(i = 0; i < expl_n; i++) {
        a = ex_life[i] < 15 ? 3 : ex_life[i] < 30 ? 2 : ex_life[i] < 40 ? 1 : 0;
        spr(sx(ex_x[i]) - 8, sy(ex_y[i]) - 8, SQ, SZ16, OBJ_EXPL + a * 4, 6);
    }
    for(i = 0; i < fw_n; i++)
        spr(sx(fw_x[i]) - 4, sy(fw_y[i]) - 4, SQ, SZ8, OBJ_FW + fw_col[i] * 2 + (fw_life[i] > 25 ? 0 : 1), 7);
    if(won)
        for(i = 0; i < conf_n; i++) spr(wx(cf_x[i]) - 4, wy(cf_y[i]) - 4, SQ, SZ8, OBJ_CONF + cf_col[i], 7);
    for(i = 0; i < n_fb; i++)
        spr(sx(fb_x[i]) - 4, sy(fb_y[i]) - 4, SQ, SZ8, OBJ_FIRE + ((frame >> 3) & 1), 2);
    for(i = 0; i < n_jul; i++)
        spr(wx(ju_x[i] + 50) - 16, sy(ju_y[i] + FX(60)) - 16, SQ, SZ32, OBJ_BOSS, 4);
    for(i = 0; i < n_ufo; i++) spr(sx(uf_x[i]) - 8, sy(uf_y[i]) - 8, SQ, SZ16, OBJ_UFO, 3);
    for(i = 0; i < n_mine; i++) spr(wx(mi_x[i]) - 8, wy(mi_y[i]) - 8, SQ, SZ16, OBJ_MINE, 2);
    for(i = 0; i < n_obst; i++) spr(wx(ob_x[i] + 30) - 8, wy(ob_y[i] + 30) - 8, SQ, SZ16, OBJ_MON, 1);
    for(i = 0; i < n_cp; i++) spr(wx(cp_x[i]) + 1, wy(cp_y[i]), TALL, SZ32, OBJ_CP + (cp_on[i] ? 8 : 0), 5);
    /* drawFinishLine: a dashed gold line from the top down to the ground,
     * FINISH below it */
    x = wx(t_finish);
    if(x > -32 && x < 240) {
        y = (s16)W2P(height_at(FX(t_finish)) >> 8) - camy_px;
        spr(x - 12, y + 2, WIDE, SZ16, OBJ_FINISH, 5);
        for(s = y - 16; s > -16 && oam_n < 128; s -= 16) spr(x - 3, s, TALL, SZ8, OBJ_DASH, 5);
    }
    for(i = oam_n; i < 128; i++) oam[i * 4] = 0x0200;   /* hidden */
}

static void oam_flush(void)
{
    u8 i;
    volatile u16 *o;
    o = MEM_OAM;
    /* entry attributes only: the affine parameters (word 3) stay */
    for(i = 0; i < 128; i++) {
        o[0] = oam[i * 4];
        o[1] = oam[i * 4 + 1];
        o[2] = oam[i * 4 + 2];
        o += 4;
    }
    o = MEM_OAM;
    o[3] = oam[3];
    o[7] = oam[7];
    o[11] = oam[11];
    o[15] = oam[15];
}

/* ---------------- level load ---------------- */

static void scroll_regs(void)
{
    REG_BGHOFS(1) = camx_px & 511;
    REG_BGVOFS(1) = camy_px;
    REG_BGHOFS(2) = (camx_px >> 2) & 511;
    REG_BGVOFS(2) = 82 + (camy_px >> 2);
}

static u8 msg_shown;

static void load_level(void)
{
    const lv_assets_t *a;
    a = &lv_assets[level];
    dma3_copy32(CHAR_BASE(2), a->sky, (u32)(a->sky_end - a->sky) >> 2);
    dma3_copy32(SCREEN_BASE(SB_SKY), a->skymap, 4096 >> 2);
    dma3_copy32(MEM_PAL + 4 * 16, a->skypal, 256 >> 2);
    dma3_copy32((u8 *)CHAR_BASE(0) + 32, a->tex, 512 >> 2);
    tex_init(a->tex);
    dma3_copy32(MEM_PAL + TEX_PAL * 16, a->texpal, 32 >> 2);
    dma3_copy32((u8 *)OBJ_TILES + OBJ_MON * 32, a->mon, 128 >> 2);
    dma3_copy32(MEM_PAL_OBJ + 16, a->monpal, 32 >> 2);
    MEM_PAL[0] = 0;
    camx_px = (s16)W2P(camx >> 8);
    camy_px = (s16)W2P(camy >> 8);
    redraw_terrain();
    hud_clear();
    hud_title();
    hud_stats_reset();
    last_charge = 0xFF;
    last_paused = 0xFF;
    hud_message();
    msg_dirty = 0;
    draw_sprites();
    oam_flush();
    scroll_regs();
    REG_DISPCNT = DCNT_MODE0 | DCNT_OBJ_1D | DCNT_BG(0) | DCNT_BG(1) | DCNT_BG(2) | DCNT_OBJ;
    msg_shown = 1;
}

/* ---------------- level card ----------------
 * As in the 3D version: the level's name on a plain screen (the original's
 * skyColor1 at 45 %) while the level is generated, then the picture fades
 * in. */
static const u16 card_col[10] = {0x3567, 0x0D4E, 0x3189, 0x0007, 0x04E1, 0x0800, 0x294E, 0x0C00, 0x0002, 0x2C08};

static void card_show(u8 l)
{
    char buf[10];
    const char *p;
    u8 i;
    frame_wait();
    REG_DISPCNT = DCNT_MODE0 | DCNT_BG(0);
    bm_on = 0;
    MEM_PAL[0] = card_col[l];
    hud_clear();
    buf[0] = 'L'; buf[1] = 'E'; buf[2] = 'V'; buf[3] = 'E'; buf[4] = 'L'; buf[5] = ' ';
    p = utoa(l + 1);
    i = 6;
    while(*p) buf[i++] = *p++;
    buf[i] = 0;
    hud_center(8, buf, 1);
    hud_center(10, lv_names[l], 0);
}

static void level_intro(void)
{
    u32 t0;
    u8 n;
    /* a new track: the old one fades out with the screen and the new one
     * fades in over the card */
    n = music_track_for(lv_next);
    if(n != track || m_state == 1) music_change(n, 64, 12);
    fade_out();
    card_show(lv_next);
    fade_up();
    t0 = vblank_count;
    game_load_level(lv_next);
    while(vblank_count - t0 < 70) frame_wait();
    fade_out();
    load_level();
    fade_in = 2;
}

static const u16 hud_pal[64] = {
    0, 0x7FFF, 0x0842, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,        /* white */
    0, 0x035F, 0x0842, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,        /* gold */
    0, 0x03E0, 0x0842, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,        /* green */
    0, 0x001F, 0x0842, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,        /* red */
};

/* ---------------- title screen ----------------
 * Level 1 as it is at the start, the logo over it; the sky drifts and Rob
 * rolls over the hills. Start begins the game: level 1 is generated again
 * from the same seed, so the title does not change any level. */
static u16 pad_prev;

static void title_screen(void)
{
    u16 i, t, pad, pressed;
    const u16 *m;
    volatile u16 *h;
    game_load_level(0);
    load_level();
    hud_clear();
    m = (const u16 *)logomap;
    h = HUD + 3 * 32;
    for(i = 0; i < 160; i++) h[i] = m[i] ? m[i] + LOGO_BASE - 1 : 0;   /* rows 3..7 */
    hud_center(9, "GAME BOY ADVANCE EDITION", 1);
    hud_music(17, "SELECT");
    rx = FX(((s32)camx_px * 5) + 300);
    diag[0] = 0x5454;  /* "title" for the test runner: it presses Start */
    t = 0;
    while(1) {
        if(bright < 16) bright_set(bright + 1);
        frame_wait();
        oam_flush();
        REG_BGHOFS(2) = ((camx_px >> 2) + (t >> 3)) & 511;
        pad = keys_held();
        pressed = pad & ~pad_prev;
        pad_prev = pad;
        if(pressed & KEY_START) break;
        if(pressed & KEY_SELECT) {
            music_next();
            hud_music(17, "SELECT");
        }
        if((t & 31) == 0) {
            if(t & 32) hud_clear_row(13);
            else hud_center(13, "PRESS START", 0);
        }
        /* 0.4 px a frame; a turn is 2 pi 6.5 px */
        rx += FX(2);
        if((s16)W2P(rx >> 8) - camx_px > 256) rx = FX((s32)camx_px * 5 - 80);
        ry = height_at(rx) - FX(30);
        rrot += 640;
        draw_sprites();
        t++;
    }
    fade_out();
    while(keys_held() & KEY_START) frame_wait();
    diag[0] = 0;
    rng = 0x1234;      /* the same level 1 as without the title */
    game_goto_level(0);
}

/* ---------------- start-up ---------------- */

static u8 mm_mixmem[MM_MIXLEN_16KHZ] __attribute__((aligned(4)));
static u8 mm_wavemem[MM_MIXLEN_16KHZ] __attribute__((aligned(4))) EWRAM_BSS;
static u8 mm_modch[8 * MM_SIZEOF_MODCH] __attribute__((aligned(4))) EWRAM_BSS;
static u8 mm_actch[12 * MM_SIZEOF_ACTCH] __attribute__((aligned(4))) EWRAM_BSS;
static u8 mm_mixch[12 * MM_SIZEOF_MIXCH] __attribute__((aligned(4))) EWRAM_BSS;

static void sound_init(void)
{
    mm_gba_system s;
    s.mixing_mode = MM_MIX_16KHZ;
    s.mod_channel_count = 8;
    s.mix_channel_count = 12;
    s.module_channels = (mm_addr)mm_modch;
    s.active_channels = (mm_addr)mm_actch;
    s.mixing_channels = (mm_addr)mm_mixch;
    s.mixing_memory = (mm_addr)mm_mixmem;
    s.wave_memory = (mm_addr)mm_wavemem;
    s.soundbank = (mm_addr)soundbank_bin;
    mmInit(&s);
    mmSetEffectsVolume(1024);
}

static void video_init(void)
{
    u16 i, j;
    volatile u16 *p;
    REG_DISPCNT = DCNT_BLANK;
    dma3_fill32(MEM_VRAM, 0, 0x18000 >> 2);
    dma3_copy32((u8 *)CHAR_BASE(1) + 32, font, 96 * 32 / 4);
    dma3_copy32((u8 *)CHAR_BASE(1) + LOGO_BASE * 32, logo, (u32)(logo_end - logo) >> 2);
    dma3_copy32(MEM_PAL, hud_pal, 64 * 2 / 4);
    dma3_copy32(MEM_PAL + LOGO_PAL * 16, logopal, 32 >> 2);
    dma3_copy32(OBJ_TILES, obj, (u32)(obj_end - obj) >> 2);
    dma3_copy32(MEM_PAL_OBJ, objpal, 256 >> 2);
    /* beam: 15 solid tiles, colour 1..15 of palette 13 (cyan, dimmer
     * downwards); map rows 0..6 */
    for(i = 0; i < 15; i++) {
        p = CHAR_BASE(1) + (BEAM_BASE + i) * 16;
        for(j = 0; j < 16; j++) p[j] = (u16)((i + 1) * 0x1111);
        j = (u16)(15 - i);
        MEM_PAL[BEAM_PAL * 16 + 1 + i] = (u16)(((j * 11 / 15) << 5) | ((j * 13 / 15) << 10) | ((j * 4 / 15)));
    }
    p = SCREEN_BASE(SB_BEAM);
    for(i = 0; i < 7 * 32; i++) p[i] = (BEAM_BASE + (i >> 5) * 2) | (BEAM_PAL << 12);
    REG_BGCNT(0) = 0 | (1 << 2) | (SB_HUD << 8);
    REG_BGCNT(1) = 1 | (0 << 2) | (SB_TERRAIN << 8) | (1 << 14);
    REG_BGCNT(2) = 3 | (2 << 2) | (SB_SKY << 8) | (1 << 14);
    REG_BGCNT(3) = 1 | (1 << 2) | (SB_BEAM << 8);
    for(i = 0; i < 128; i++) MEM_OAM[i * 4] = 0x0200;
    bright = 0;
    bright_set(0);
    REG_DISPCNT = DCNT_MODE0 | DCNT_OBJ_1D;
}

int main(void)
{
    u16 pad, v, lines;
    u8 cnt;
    REG_WAITCNT = 0x4317;   /* ROM 3/1 wait states, prefetch */
    video_init();
    REG_DISPSTAT = 0x0008;  /* vblank interrupt */
    REG_IE = 0x0001;
    REG_IME = 1;
    sound_init();
    sfx_init();
    track = 0;
    music_skip = 0;
    m_state = 0;
    m_vol = 0;
    mmStart(track_mod[0], MM_PLAY_LOOP);
    mmSetModuleVolume(0);
    m_in = 12;
    m_state = 2;
    rng = 0x1234;
    game_init();
    pad_prev = 0;
    title_screen();
    cnt = 0;
    prof_max = 0;
    lines = 0;
    while(1) {
        frame_wait();
        oam_flush();
        scroll_regs();
        if(fade_in && ++fade_ct >= fade_in) {
            fade_ct = 0;
            bright_set(bright + 1);
            if(bright >= 16) fade_in = 0;
        }
        if(level_changed) {
            level_changed = 0;
            level_intro();
            continue;
        }
        pad = keys_held();
        if(paused && (pad & ~pad_prev & KEY_A)) {
            music_next();
            last_paused = 0xFF;   /* the pause text shows the new name */
        }
        pad_prev = pad;
        game_frame(pad);
        sfx_frame();
        if(level_changed) continue;
        camx_px = (s16)W2P(camx >> 8);
        camy_px = (s16)W2P(camy >> 8);
        if(cam_jump) {
            /* the camera jumped to Rob (reset, abduction): redraw at once
             * and fade in from black */
            cam_jump = 0;
            bright_set(0);
            redraw_terrain();
            fade_ct = 0;
            fade_in = 1;
        }
        stream_terrain();
        if(msg_dirty) {
            msg_dirty = 0;
            hud_message();
        }
        hud_stats();
        hud_charge();
        hud_pause();
        draw_sprites();
        beam_build();
        /* scanlines since the vblank started (line 160) */
        v = REG_VCOUNT;
        v = v >= 160 ? v - 160 : v + 68;
        if(v > lines) lines = v;
        if(++cnt == 64) {
            prof_max = lines;
            lines = 0;
            cnt = 0;
        }
        diag[0] = 0x5252;
        diag[1] = level;
        diag[2] = (s16)(rx >> 8);
        diag[3] = (s16)(ry >> 8);
        diag[4] = started | (over << 1) | (won << 2) | (paused << 3);
        diag[5] = prof_max;
        diag[6] = dist_m;
        diag[7] = frame;
    }
    return 0;
}
