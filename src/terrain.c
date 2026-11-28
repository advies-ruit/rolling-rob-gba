/* Terrain: generateMountain()/getTerrainHeight()/getSlope() from the
 * original, in integers, as in the SNES port (the same random sequence,
 * so the same levels). Points are whole world units; per segment the slope
 * is kept in 8.8. */
#include "rr.h"

u16 t_px[MAXPTS], t_py[MAXPTS];
s16 t_sl[MAXPTS];
u16 t_n, t_finish, t_cols;
u8 colh[MAXCOLS] EWRAM_BSS;
u16 rng;
s16 h_sl;

/* level table: num_points, steepness * 10 */
static const u16 lv_points[LEVELS] = { 60, 85, 110, 140, 175, 215, 260, 310, 365, 425 };
static const u8 lv_steep[LEVELS] = { 3, 5, 7, 9, 11, 13, 15, 17, 19, 21 };

u16 rand16(void)
{
    rng ^= rng << 7;
    rng ^= rng >> 9;
    rng ^= rng << 8;
    return rng;
}

/* 0..n-1 */
u16 rnd(u16 n)
{
    return rand16() % n;
}

/* the segment with px[i] <= x < px[i + 1] (binary search) */
static u16 segment(u16 x)
{
    u16 lo, hi, mid;
    lo = 0;
    hi = t_n - 1;
    while(lo + 1 < hi) {
        mid = (lo + hi) >> 1;
        if(t_px[mid] <= x) lo = mid;
        else hi = mid;
    }
    return lo;
}

/* getTerrainHeight: 600 outside the terrain, slope 0 */
s32 height_at(s32 xfx)
{
    u16 s;
    if(xfx < 0 || (xfx >> 8) > t_px[t_n - 1]) {
        h_sl = 0;
        return FX(600);
    }
    s = segment((u16)(xfx >> 8));
    h_sl = t_sl[s];
    return FX(t_py[s]) + (((xfx - FX(t_px[s])) * h_sl) >> 8);
}

void terrain_generate(u8 level)
{
    u16 i, n, cx, steep, c;
    s16 cy, dy;
    n = lv_points[level];
    steep = lv_steep[level] * 12; /* 120 * steepness */
    t_px[0] = 0;
    t_py[0] = 200;
    cx = 0;
    cy = 200;
    for(i = 1; i < n; i++) {
        cx += 30 + rnd(40);
        cy += (s16)rnd(steep) - 20;
        if(cy < 400) cy = 400;
        if(cy > 950) cy = 950;
        t_px[i] = cx;
        t_py[i] = cy;
    }
    t_px[n] = cx + 150;
    t_py[n] = 1080;
    t_n = n + 1;
    t_finish = cx - 300;
    for(i = 0; i + 1 < t_n; i++) {
        dy = (s16)t_py[i + 1] - (s16)t_py[i];
        t_sl[i] = (s16)(((s32)dy << 8) / (s16)(t_px[i + 1] - t_px[i]));
    }
    t_sl[t_n - 1] = 0;
    /* surface per pixel column (world x = 5 * column), as the SNES port:
     * the segment with px[s] < x <= px[s + 1] */
    t_cols = t_px[t_n - 1] / 5 + 1;
    if(t_cols > MAXCOLS - 64) t_cols = MAXCOLS - 64;
    {
        u16 s, x;
        s32 h;
        s = 0;
        for(c = 0; c < t_cols; c++) {
            x = c * 5;
            while(s + 2 < t_n && t_px[s + 1] < x) s++;
            h = FX(t_py[s]) + (s32)(x - t_px[s]) * t_sl[s];
            h = (h >> 8) / 5;
            colh[c] = h < 0 ? 0 : h > 255 ? 255 : (u8)h;
        }
    }
    /* the camera can look past the last point (to t_finish + 500): those
     * columns repeat the last height (the bottom) */
    for(c = t_cols; c < t_cols + 64; c++) colh[c] = colh[t_cols - 1];
}
