/* Game flow and Rob's physics: updatePhysics(), pushRob(), the space
 * jump, the camera and the win/lose flow of the original, as in the SNES
 * port (its explosions, confetti and fireworks were 65816 assembly there). */
#include "rr.h"

s32 rx, ry;
s16 rvx, rvy;
u16 rrot;
u8 jumps, onground;
u8 level, started, over, won, paused;
s32 camx, camy;
u16 dist_m, goal_m;
u16 frame, level_steps;
u8 t_sub, t_ten;
u16 t_sec;
static s16 dist_next;
static u16 over_at, adv_steps;
const char *msg;
u8 msg_dirty;
u8 charging_on;
u16 charge_frames;
u8 level_changed;
u8 expl_n;
s32 ex_x[12], ex_y[12];
s16 ex_vx[12], ex_vy[12], ex_life[12];
u8 conf_n;
s16 cf_x[24], cf_y[24], cf_vx[24], cf_vy[24];
u8 cf_col[24];
/* fireworks while won (createFirework/updateFireworks): bursts of 16
 * particles (the original has 50) every 20 frames, life 50 frames */
u8 fw_n, fw_timer;
s32 fw_x[MAX_FW], fw_y[MAX_FW];
s16 fw_vx[MAX_FW], fw_vy[MAX_FW], fw_life[MAX_FW];
u8 fw_col[MAX_FW];
static u16 prev_pad;
static s32 cam_target_y(void);

static const char *const m_start[] = {
    "Let's f*cking roll!", "Holy sh*t, here we go!", "Time to get baked and roll!",
    "Hell yeah, let's do this!", "F*ck yeah, rolling out!",
};
static const char *const m_abduct[] = {
    "Holy sh*t! The UFO set you back 20 meters!", "F*ck! Abducted and dumped back!",
    "Damn aliens! They got you!", "UFO got your ass! Back 20 meters!",
};
static const char *const m_fire[] = {
    "Julian's fire roasted your ass! Game over!", "Holy sh*t! Julian's fireball f*cked you up!",
    "Damn! Julian burned you to a crisp!", "F*ck! Julian's fire killed you! Try again!",
};
static const char *const m_julian[] = {
    "Julian crushed you! Boss fight failed!", "Holy sh*t! Julian destroyed your ass!",
    "Damn! You got too close to Julian!", "F*ck! Julian killed you! Dodge better!",
};
static const char *const m_mine[] = {
    "BOOM! You hit a f*cking mine! Game over!", "Holy sh*t! Mine explosion! You're dead!",
    "Damn! That mine blew your ass up!", "F*ck! Mine detonated! Try again!",
};
static const char *const m_fall[] = {
    "Oh sh*t! You fell off the damn mountain!", "F*ck! Gravity's a b*tch, try again!",
    "Damn it! You ate sh*t hard!", "Aw hell, you f*cked that up!", "Sh*t! Down you go!",
};
static const char *const m_cp[] = {
    "Checkpoint reached! Keep going!", "F*ck yeah! Checkpoint saved!",
    "Holy sh*t! Checkpoint activated!", "Damn! Checkpoint is yours!",
};
static const char *const m_win[] = {
    "F*ck yeah! Level crushed!", "Holy sh*t, you did it! Level complete!",
    "Damn, that was sick! Level done!", "Hell yeah! Level in the bag!",
    "Shit yeah! Level demolished!",
};
static const char m_hint[] = "A jumps, twice in the air! Hold B for a power launch!";
static const char m_all[] = "Holy f*cking sh*t! You beat ALL the levels! You're a goddamn legend!";

static void say(const char *s)
{
    msg = s;
    msg_dirty = 1;
}

static void start_game(void)
{
    if(!started) {
        started = 1;
        say(m_start[rnd(5)]);
    }
}

/* explode(): 6 particles while there is room, one per quarter in turn,
 * the angle random within it; speed 3..6 sideways, 2..5 up or down */
static void explode(s32 x, s32 y)
{
    u8 i, a, q;
    s16 c, s;
    for(i = 0; i < 6 && expl_n < 12; i++) {
        a = (u8)rnd(64);
        q = i & 3;
        c = (s16)(cos_tab[a] * (3 + rnd(4)));
        s = (s16)(cos_tab[64 - a] * (2 + rnd(4)));
        ex_x[expl_n] = x;
        ex_y[expl_n] = y;
        ex_vx[expl_n] = (q == 1 || q == 2) ? -c : c;
        ex_vy[expl_n] = q < 2 ? -s : s;
        ex_life[expl_n] = 50;
        expl_n++;
    }
    sfx_boom(x);
}

static void confetti(void)
{
    u8 i;
    s16 x0, y0;
    x0 = (s16)(rx >> 8) - 200;
    y0 = (s16)(ry >> 8);
    for(i = 0; i < 24; i++) {
        cf_x[i] = x0 + (s16)rnd(400);
        cf_y[i] = y0 - (s16)rnd(200);
        cf_vx[i] = (s16)rnd(1280) - 640;
        cf_vy[i] = -(s16)rnd(2560) - 1280;
        cf_col[i] = i & 3;
    }
    conf_n = 24;
}

static void spawn_rob(void)
{
    if(last_cp >= 0) {
        rx = FX(cp_x[last_cp] + 100);
        ry = FX(cp_y[last_cp]);
    }
    else {
        rx = FX(200);
        ry = FX(150);
    }
    rvx = rvy = 0;
    rrot = 0;
    jumps = 0;
    onground = 0;
    dist_m = last_cp >= 0 ? (u16)(((rx >> 8) - 200) / 10) : 0;
    dist_next = 200 + 10 * (s16)(dist_m + 1);
}

/* set on a reset or abduction: camera() jumps to Rob when he is far off
 * screen (main.c redraws behind a quick fade from black) instead of the
 * long pan back */
u8 cam_snap, cam_jump;

void game_reset_level(void)
{
    spawn_rob();
    cam_snap = 1;
    if(last_cp < 0) {
        level_steps = 0;
        t_sub = t_ten = 0;
        t_sec = 0;
    }
    started = over = won = 0;
    adv_steps = 0;
    beam_on = 0;
    beam_ufo = -1;
    beam_prog = 0;
    expl_n = 0;
    conf_n = 0;
    fw_n = 0;
    fw_timer = 0;
    charging_on = 0;
    say(m_hint);
    sfx_reset();
}

void game_init(void)
{
    paused = 0;
    cam_snap = cam_jump = 0;
    frame = 0;
    level_steps = 0;
    t_sub = t_ten = 0;
    t_sec = 0;
    dist_next = 210;
    prev_pad = 0;
    msg = 0;
    msg_dirty = 0;
    charging_on = 0;
    charge_frames = 0;
    expl_n = 0;
    conf_n = 0;
    fw_n = 0;
    fw_timer = 0;
    started = over = won = 0;
    last_cp = -1;
    beam_on = 0;
    beam_ufo = -1;
    beam_prog = 0;
    n_fb = 0;
    level_changed = 0;
    over_at = 0;
    adv_steps = 0;
}

/* a level change waits for main.c: it shows the level card first and
 * generates the level behind it (game_load_level) */
u8 lv_next;

void game_goto_level(u8 l)
{
    lv_next = l;
    level_changed = 1;
}

void game_load_level(u8 l)
{
    if(l >= LEVELS) l = LEVELS - 1;
    level = l;
    terrain_generate(l);
    entities_generate(l);
    goal_m = t_finish / 10;
    camx = 0;
    last_cp = -1;
    game_reset_level();
    camy = cam_target_y();
    if(camy > FX(CAM_MAXY)) camy = FX(CAM_MAXY);
}

static void push_rob(u16 power)
{
    start_game();
    if(jumps < 2) {
        rvx += 1024 + (s16)(power << 2);
        rvy += -768 - (s16)(power * 5);
        if(rvx > 6400) rvx = 6400;
        if(rvy < -5120) rvy = -5120;
        jumps++;
        sfx_launch(power);
    }
}

static u8 reset_allowed(void)
{
    return over && !won && (u16)(frame - over_at) >= 42;
}

static void space_pressed(void)
{
    if(won && level < LEVELS - 1) {
        game_goto_level(level + 1);
        return;
    }
    if(reset_allowed()) {
        game_reset_level();
        return;
    }
    if(!over && !won) {
        start_game();
        if(jumps < 2) {
            rvx += 1024;
            rvy = -2048;
            jumps++;
            sfx_jump(jumps);
        }
    }
}

static void die(const char *const *list, u8 n)
{
    over = 1;
    over_at = frame;
    say(list[rnd(n)]);
}

static void physics(u16 pad)
{
    s32 th;
    s16 d;
    if(over && expl_n == 0 && !won) return;
    if(started && !over && !won) {
        level_steps++;
        if(++t_sub == 6) {
            t_sub = 0;
            if(++t_ten == 10) {
                t_ten = 0;
                t_sec++;
            }
        }
        if(pad & KEY_LEFT) rvx -= 128;
        if(pad & KEY_RIGHT) rvx += 128;
        if(pad & KEY_UP) rvy -= 77;
        if(pad & KEY_DOWN) rvy += 77;
        rvy += 102;
        rvx -= (s16)(((s32)rvx * 5) >> 8);
        rx += rvx;
        ry += rvy;
        rrot += (u16)(rvx << 1);
        d = onground;   /* landing sound: it was in the air and fell fast */
        onground = 0;
        th = height_at(rx);
        if(ry + FX(30) > th) {
            if(!d && rvy > 640) sfx_land(rvy);
            ry = th - FX(30);
            rvy = -(s16)(((s32)rvy * 154) >> 8);
            if(rvy > -128 && rvy < 128) rvy = 0;
            onground = 1;
            jumps = 0;
            rvx += h_sl >> 1;   /* slope at rx, from height_at(rx) above */
        }
        entities_collide();
        if(c_abduct) {
            say(m_abduct[rnd(4)]);
            cam_snap = 1;
        }
        if(c_cphit) {
            say(m_cp[rnd(4)]);
            sfx_checkpoint();
        }
        if(c_death != DEATH_NONE) {
            explode(rx, ry);
            if(c_death == DEATH_FIRE) {
                explode(c_dx, c_dy);
                die(m_fire, 4);
            }
            else if(c_death == DEATH_JULIAN) die(m_julian, 4);
            else {
                explode(c_dx, c_dy);
                die(m_mine, 4);
            }
            return;
        }
        /* dist_m = max over time of ((x - 200) / 10) */
        d = (s16)(rx >> 8);
        while(d >= dist_next) {
            dist_m++;
            dist_next += 10;
        }
        if((rx >> 8) >= t_finish && !won) {
            won = 1;
            over = 1;
            confetti();
            sfx_win();
            adv_steps = 0;
            if(level >= LEVELS - 1) say(m_all);
            else say(m_win[rnd(5)]);
        }
        if(ry > FX(1130) && !won) {
            die(m_fall, 5);
            sfx_fall();
        }
    }
    if(won && level < LEVELS - 1) {
        adv_steps++;
        if(adv_steps == 300) {
            game_goto_level(level + 1);
            return;
        }
    }
    entities_step(started, started && !over);
}

/* effects(): explosion particles (gravity 0.2, life 50), the fireworks
 * (gravity 0.1, life 50) and, when won, the falling confetti */
static void effects(void)
{
    s8 i;
    u8 j;
    for(i = (s8)expl_n - 1; i >= 0; i--) {
        ex_vy[i] += 51;
        ex_x[i] += ex_vx[i];
        ex_y[i] += ex_vy[i];
        if(--ex_life[i] <= 0) {
            j = --expl_n;
            ex_x[i] = ex_x[j];
            ex_y[i] = ex_y[j];
            ex_vx[i] = ex_vx[j];
            ex_vy[i] = ex_vy[j];
            ex_life[i] = ex_life[j];
        }
    }
    for(i = (s8)fw_n - 1; i >= 0; i--) {
        fw_x[i] += fw_vx[i];
        fw_y[i] += fw_vy[i];
        fw_vy[i] += 26;
        if(--fw_life[i] <= 0) {
            j = --fw_n;
            fw_x[i] = fw_x[j];
            fw_y[i] = fw_y[j];
            fw_vx[i] = fw_vx[j];
            fw_vy[i] = fw_vy[j];
            fw_life[i] = fw_life[j];
            fw_col[i] = fw_col[j];
        }
    }
    if(won) {
        for(j = 0; j < conf_n; j++) {
            cf_vy[j] += 77;
            cf_x[j] += cf_vx[j] >> 8;
            cf_y[j] += cf_vy[j] >> 8;
            if(cf_y[j] > (s16)((camy >> 8) + VIEW_H + 50)) {
                cf_x[j] = (s16)(camx >> 8) + (s16)rnd(VIEW_W);
                cf_y[j] = (s16)(camy >> 8) - 20;
                cf_vy[j] = (s16)rnd(512);
            }
        }
    }
}

/* createFirework(): a burst of 16 at a random spot in the upper half of
 * the view, 22.5 degrees apart, speed 2..5, one of 6 colours each */
static void firework(void)
{
    u8 i, j, a;
    s16 c, s, sp;
    s32 x, y;
    while(fw_n > MAX_FW - 16) {
        /* the oldest burst gives way */
        for(j = 0; j + 16 < fw_n; j++) {
            fw_x[j] = fw_x[j + 16];
            fw_y[j] = fw_y[j + 16];
            fw_vx[j] = fw_vx[j + 16];
            fw_vy[j] = fw_vy[j + 16];
            fw_life[j] = fw_life[j + 16];
            fw_col[j] = fw_col[j + 16];
        }
        fw_n -= 16;
    }
    x = (camx >> 8) + rnd(VIEW_W);
    y = (camy >> 8) + rnd(VIEW_H / 2);
    for(i = 0; i < 16; i++) {
        j = fw_n++;
        sp = 512 + (s16)rnd(768);
        a = (i & 3) << 4;
        c = (s16)((cos_tab[a] * sp) >> 8);
        s = (s16)((cos_tab[64 - a] * sp) >> 8);
        switch(i >> 2) {
        case 0: fw_vx[j] = c; fw_vy[j] = s; break;
        case 1: fw_vx[j] = -s; fw_vy[j] = c; break;
        case 2: fw_vx[j] = -c; fw_vy[j] = -s; break;
        default: fw_vx[j] = s; fw_vy[j] = -c; break;
        }
        fw_x[j] = FX(x);
        fw_y[j] = FX(y);
        fw_life[j] = 50;
        fw_col[j] = (u8)rnd(6);
    }
    sfx_burst((s16)x);
}

/* the original's camera target: Rob a third from the left, half way down;
 * the GBA shows 800 of the 1080 units in height, so the target also keeps
 * the ground under Rob in view as long as Rob stays in it too */
static s32 cam_target_y(void)
{
    s32 t, g;
    t = ry - FX(VIEW_H / 2);
    g = height_at(rx) + FX(80) - FX(VIEW_H);
    if(g > t) t = g;
    if(t > ry - FX(50)) t = ry - FX(50);
    if(t < 0) t = 0;
    return t;
}

static void camera(void)
{
    s32 t, d, maxx;
    t = rx - FX(VIEW_W / 3);
    if(t < 0) t = 0;
    d = t - camx;
    camx += (d >> 4) + (d >> 5) + (d >> 7);
    t = cam_target_y();
    d = t - camy;
    camy += (d >> 4) + (d >> 6);
    maxx = FX((s32)t_finish + 500 - VIEW_W);
    if(maxx < 0) maxx = 0;
    if(cam_snap) {
        cam_snap = 0;
        t = rx - FX(VIEW_W / 3);
        if(t < 0) t = 0;
        if(t > maxx) t = maxx;
        d = t - camx;
        if(d > FX(1200) || d < -FX(1200)) {
            camx = t;
            t = cam_target_y();
            if(t > FX(CAM_MAXY)) t = FX(CAM_MAXY);
            camy = t;
            cam_jump = 1;
        }
    }
    if(camx > maxx) camx = maxx;
    if(camy < 0) camy = 0;
    if(camy > FX(CAM_MAXY)) camy = FX(CAM_MAXY);
}

void game_frame(u16 pad)
{
    u16 pressed, released;
    pressed = pad & ~prev_pad;
    released = prev_pad & ~pad;
    prev_pad = pad;
    frame++;
    if(pressed & KEY_START) paused = !paused;
    if(paused) {
        if(pressed & KEY_L) game_goto_level(level == 0 ? LEVELS - 1 : level - 1);
        if(pressed & KEY_R) game_goto_level(level + 1 >= LEVELS ? 0 : level + 1);
        if(pressed & KEY_SELECT) {
            game_goto_level(level);
            paused = 0;
        }
        return;
    }
    if(pressed & KEY_SELECT) game_reset_level();
    if(pressed & K_JUMP) space_pressed();
    /* hold to charge, release to launch (a tap is a jump) */
    if(pressed & K_CHARGE) {
        if(won) {
            if(level < LEVELS - 1) game_goto_level(level + 1);
            else game_goto_level(0);
        }
        else if(reset_allowed()) game_reset_level();
        else if(!over) {
            charging_on = 1;
            charge_frames = 0;
        }
    }
    if(charging_on) {
        charge_frames++;
        if(released & K_CHARGE || !(pad & K_CHARGE)) {
            charging_on = 0;
            if(!over) {
                if(charge_frames < 9) space_pressed();
                else push_rob(charge_frames >= 29 ? 256 : (u16)(charge_frames * 256 / 29));
            }
        }
    }
    if(won && level == LEVELS - 1 && (pressed & K_JUMP)) game_goto_level(0);
    physics(pad);
    effects();
    if(won) {
        if(++fw_timer == 20) {
            fw_timer = 0;
            firework();
        }
    }
    camera();
}
