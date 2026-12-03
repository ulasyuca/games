#include "game.h"
#include "render.h"
#include <stdio.h>

void audio_reset_voices(void);

enum { ST_MAIN, ST_SETUP, ST_TRAINING, ST_SETTINGS, ST_CONTROLS, ST_PLAY, ST_PAUSE };
static int state = ST_MAIN, sel = 0, prev_state = ST_MAIN;
static int running = 1;
static MatchConfig cfg = {MODE_TDM, MAP_DOCKYARD, 4, DIFF_REGULAR, 1, 1, W_RK7, W_P9, TRAIN_CHALLENGE};
static float menu_t;

static const int primaries[] = {W_RK7, W_VEX, W_BRAKE, W_HAMMER, W_MARKSMAN, W_LONGBOW};
static const int secondaries[] = {W_P9, W_MAG, W_KNIFE};
static const char *mode_names[] = {"FREE FOR ALL", "TEAM DEATHMATCH", "GUN GAME", "TRAINING"};
static const char *diff_names[] = {"RECRUIT", "REGULAR", "HARDENED", "VETERAN"};
static const char *mode_desc[] = {
    "EVERY SOLDIER FOR THEMSELVES. FIRST TO THE KILL LIMIT WINS.",
    "TWO SQUADS. YOUR TEAM OF BOTS VS THEIRS.",
    "EVERY KILL UPGRADES YOUR GUN. FINISH WITH A KNIFE KILL.",
};

static int idx_of(const int *arr, int n, int v) {
    for (int i = 0; i < n; i++) if (arr[i] == v) return i;
    return 0;
}

#define WHITE RGB(240, 240, 236)
#define YELLOW RGB(255, 214, 80)
#define GREY RGB(150, 150, 146)

/* animated 3D backdrop: slow flyover of a map */
static void draw_backdrop(float t) {
    World *w = &g_world;
    float cx = w->w * 0.5f, cz = w->h * 0.5f;
    float a = t * 0.08f;
    V3 cam = v3(cx + sinf(a) * 12, 7.5f, cz + cosf(a) * 12);
    float yaw = atan2f(cx - cam.x, cz - cam.z) + 0.3f;
    r_begin3d(cam, yaw, -0.32f, 70);
    r_set_fog(w->sky_hor, w->fog_s, w->fog_e);
    r_sky(w->sky_top, w->sky_hor, w->ground1);
    world_draw(cam);
    r_flush();
    r_darken(120);
}

static void draw_title(const char *sub) {
    r_text_shadow(24, 18, "FRONTLINE", WHITE, 4);
    r_text_shadow(24 + r_text_w("FRONTLINE", 4) + 10, 18, "OPS", YELLOW, 4);
    r_rect(24, 50, 200, 2, YELLOW);
    if (sub) r_text_shadow(24, 58, sub, GREY, 1);
}

typedef struct { const char *label; char value[32]; int enabled; } Item;

static void draw_items(Item *it, int n, int y0) {
    for (int i = 0; i < n; i++) {
        int y = y0 + i * 17;
        int s = i == sel;
        if (s) {
            r_rect_a(20, y - 4, 300, 15, YELLOW, 50);
            r_rect(20, y - 4, 3, 15, YELLOW);
        }
        uint32_t c = !it[i].enabled ? RGB(90, 90, 90) : (s ? YELLOW : WHITE);
        r_text_shadow(30, y, it[i].label, c, 1);
        if (it[i].value[0]) {
            char b[40];
            sprintf(b, s ? "< %s >" : "%s", it[i].value);
            r_text_right(312, y, b, c, 1);
        }
    }
}

static void nav(const Input *in, int n, Item *it) {
    if (in->pressed & BTN_DOWN) { do sel = (sel + 1) % n; while (it && !it[sel].enabled); snd_play(SND_BLIP, 0.3f, 0); }
    if (in->pressed & BTN_UP) { do sel = (sel + n - 1) % n; while (it && !it[sel].enabled); snd_play(SND_BLIP, 0.3f, 0); }
}

static void go(int st) { prev_state = state; state = st; sel = 0; }

static void start_match(void) {
    snd_play(SND_STREAK, 0.6f, 0);
    audio_reset_voices();
    game_start(&cfg);
    state = ST_PLAY;
}

static void menu_main(const Input *in) {
    Item it[5] = {{"MULTIPLAYER  (VS BOTS)", "", 1}, {"TRAINING", "", 1}, {"SETTINGS", "", 1}, {"CONTROLS", "", 1}, {"QUIT", "", 1}};
    nav(in, 5, it);
    if (in->pressed & BTN_CROSS) {
        snd_play(SND_SELECT, 0.5f, 0);
        if (sel == 0) go(ST_SETUP);
        else if (sel == 1) go(ST_TRAINING);
        else if (sel == 2) go(ST_SETTINGS);
        else if (sel == 3) go(ST_CONTROLS);
        else running = 0;
        return;
    }
    draw_title("OFFLINE COMBAT VS AI SOLDIERS");
    draw_items(it, 5, 100);
    r_text(24, SCR_H - 14, "X SELECT   O BACK", GREY, 1);
    r_text_right(SCR_W - 8, SCR_H - 14, "V1.0", GREY, 1);
}

static void cycle(int *v, int n, int dir) { *v = (*v + dir + n) % n; }

static void menu_setup(const Input *in) {
    int gg = cfg.mode == MODE_GUNGAME;
    Item it[9] = {
        {"MODE", "", 1}, {"MAP", "", 1}, {cfg.mode == MODE_TDM ? "TEAM SIZE" : "BOTS", "", 1}, {"BOT DIFFICULTY", "", 1},
        {"SCORE LIMIT", "", !gg}, {"TIME LIMIT", "", 1}, {"PRIMARY", "", !gg}, {"SECONDARY", "", !gg}, {"START MATCH", "", 1}};
    if (cfg.mode == MODE_TRAINING) cfg.mode = MODE_TDM;
    if (cfg.mode == MODE_TDM) cfg.bots = clampi(cfg.bots, 2, 5);
    else cfg.bots = clampi(cfg.bots, 2, 9);
    strcpy(it[0].value, mode_names[cfg.mode]);
    strcpy(it[1].value, g_map_names[cfg.map]);
    sprintf(it[2].value, cfg.mode == MODE_TDM ? "%dV%d" : "%d", cfg.mode == MODE_TDM ? cfg.bots + 1 : cfg.bots,
            cfg.mode == MODE_TDM ? cfg.bots + 1 : 0);
    if (cfg.mode != MODE_TDM) sprintf(it[2].value, "%d", cfg.bots);
    strcpy(it[3].value, diff_names[cfg.difficulty]);
    sprintf(it[4].value, gg ? "-" : "%d", game_mode_score_limit(cfg.mode, cfg.score_limit_idx));
    sprintf(it[5].value, "%d MIN", (int)game_time_limit(cfg.time_limit_idx) / 60);
    strcpy(it[6].value, gg ? "-" : g_weapons[cfg.primary].name);
    strcpy(it[7].value, gg ? "-" : g_weapons[cfg.secondary].name);
    nav(in, 9, it);
    int dir = (in->pressed & BTN_RIGHT) ? 1 : ((in->pressed & BTN_LEFT) ? -1 : 0);
    if ((in->pressed & BTN_CROSS) && sel < 8) dir = 1;
    if (dir) {
        snd_play(SND_BLIP, 0.3f, 0);
        int p, s;
        switch (sel) {
        case 0: cycle(&cfg.mode, 3, dir); break;
        case 1: cycle(&cfg.map, 3, dir); break;
        case 2: cfg.bots += dir; break;
        case 3: cycle(&cfg.difficulty, DIFF_COUNT, dir); break;
        case 4: cycle(&cfg.score_limit_idx, 3, dir); break;
        case 5: cycle(&cfg.time_limit_idx, 3, dir); break;
        case 6: p = idx_of(primaries, 6, cfg.primary); cycle(&p, 6, dir); cfg.primary = primaries[p]; break;
        case 7: s = idx_of(secondaries, 3, cfg.secondary); cycle(&s, 3, dir); cfg.secondary = secondaries[s]; break;
        }
        if (cfg.map == MAP_RANGE) cfg.map = MAP_DOCKYARD;
    }
    if ((in->pressed & BTN_CROSS) && sel == 8) { start_match(); return; }
    if (in->pressed & BTN_CIRCLE) { go(ST_MAIN); return; }
    draw_title("MULTIPLAYER - VS BOTS");
    draw_items(it, 9, 76);
    r_rect_a(330, 76, 142, 140, RGB(10, 12, 14), 150);
    /* mode description, wrapped */
    const char *d = mode_desc[cfg.mode];
    char line[24];
    int y = 82, len = (int)strlen(d), i = 0;
    while (i < len) {
        int n = len - i < 22 ? len - i : 22;
        if (i + n < len) { int k = n; while (k > 0 && d[i + k] != ' ') k--; if (k > 0) n = k; }
        memcpy(line, d + i, n); line[n] = 0;
        r_text(336, y, line, WHITE, 1);
        y += 10; i += n;
        while (d[i] == ' ') i++;
    }
    if (!gg) {
        const WeaponDef *w = &g_weapons[sel == 7 ? cfg.secondary : cfg.primary];
        y += 8;
        r_text(336, y, w->name, YELLOW, 1); y += 12;
        char b[32];
        float dmgv = w->dmg * w->pellets;
        const char *lab[4] = {"DAMAGE", "FIRE RATE", "RANGE", "MOBILITY"};
        float val[4] = {dmgv / 150.0f, w->rpm / 900.0f, w->range_min / 120.0f, (w->move_mult - 0.8f) / 0.3f};
        for (int k = 0; k < 4; k++) {
            r_text(336, y, lab[k], GREY, 1);
            r_rect(396, y + 1, 70, 5, RGB(50, 50, 50));
            r_rect(396, y + 1, (int)(70 * clampf(val[k], 0.05f, 1)), 5, WHITE);
            y += 11;
        }
        sprintf(b, "MAG %d", w->mag);
        if (w->type != WT_MELEE) r_text(336, y, b, GREY, 1);
    }
    r_text(24, SCR_H - 14, "LEFT/RIGHT CHANGE   X START   O BACK", GREY, 1);
}

static void menu_training(const Input *in) {
    Item it[4] = {{"TARGET CHALLENGE", "", 1}, {"FREE PRACTICE", "", 1}, {"PRIMARY", "", 1}, {"BACK", "", 1}};
    strcpy(it[2].value, g_weapons[cfg.primary].name);
    nav(in, 4, it);
    int dir = (in->pressed & BTN_RIGHT) ? 1 : ((in->pressed & BTN_LEFT) ? -1 : 0);
    if (sel == 2 && dir) { int p = idx_of(primaries, 6, cfg.primary); cycle(&p, 6, dir); cfg.primary = primaries[p]; snd_play(SND_BLIP, 0.3f, 0); }
    if (in->pressed & BTN_CROSS) {
        if (sel <= 1) {
            MatchConfig save = cfg;
            cfg.mode = MODE_TRAINING;
            cfg.train_kind = sel == 0 ? TRAIN_CHALLENGE : TRAIN_FREE;
            start_match();
            cfg = save;
            return;
        }
        if (sel == 2) { int p = idx_of(primaries, 6, cfg.primary); cycle(&p, 6, 1); cfg.primary = primaries[p]; }
        if (sel == 3) { go(ST_MAIN); return; }
    }
    if (in->pressed & BTN_CIRCLE) { go(ST_MAIN); return; }
    draw_title("TRAINING - FIRING RANGE");
    draw_items(it, 4, 100);
    char b[48];
    if (g_settings.best_challenge > 0) {
        int t = (int)g_settings.best_challenge;
        sprintf(b, "BEST CHALLENGE TIME: %d:%02d.%d", t / 60, t % 60, (int)(g_settings.best_challenge * 10) % 10);
        r_text(30, 180, b, YELLOW, 1);
    }
    r_text(30, 196, "CHALLENGE: DESTROY 20 POP-UP TARGETS FAST.", GREY, 1);
    r_text(30, 207, "PRACTICE: UNLIMITED AMMO, SELECT SWAPS GUNS.", GREY, 1);
}

static void menu_settings(const Input *in) {
    Item it[7] = {{"LOOK SENSITIVITY", "", 1}, {"AIM-DOWN-SIGHT SENSITIVITY", "", 1}, {"INVERT LOOK", "", 1},
                  {"AIM ASSIST", "", 1}, {"VOLUME", "", 1}, {"SHOW FPS", "", 1}, {"BACK", "", 1}};
    sprintf(it[0].value, "%.1f", g_settings.sens);
    sprintf(it[1].value, "%.1f", g_settings.ads_sens);
    strcpy(it[2].value, g_settings.invert_y ? "ON" : "OFF");
    strcpy(it[3].value, g_settings.aim_assist ? "ON" : "OFF");
    sprintf(it[4].value, "%d", g_settings.volume);
    strcpy(it[5].value, g_settings.show_fps ? "ON" : "OFF");
    nav(in, 7, it);
    int dir = (in->pressed & BTN_RIGHT) ? 1 : ((in->pressed & BTN_LEFT) ? -1 : 0);
    if ((in->pressed & BTN_CROSS) && sel < 6) dir = 1;
    if (dir) {
        snd_play(SND_BLIP, 0.3f, 0);
        switch (sel) {
        case 0: g_settings.sens = clampf(g_settings.sens + dir * 0.1f, 0.3f, 2.5f); break;
        case 1: g_settings.ads_sens = clampf(g_settings.ads_sens + dir * 0.1f, 0.3f, 2.0f); break;
        case 2: g_settings.invert_y ^= 1; break;
        case 3: g_settings.aim_assist ^= 1; break;
        case 4: g_settings.volume = clampi(g_settings.volume + dir, 0, 10); break;
        case 5: g_settings.show_fps ^= 1; break;
        }
    }
    if (((in->pressed & BTN_CROSS) && sel == 6) || (in->pressed & BTN_CIRCLE)) {
        settings_save();
        state = prev_state == ST_PAUSE ? ST_PAUSE : ST_MAIN;
        sel = 0;
        return;
    }
    if (prev_state != ST_PAUSE) draw_title("SETTINGS");
    else r_text_shadow(24, 30, "SETTINGS", WHITE, 3);
    draw_items(it, 7, 90);
}

static void menu_controls(const Input *in) {
    if (in->pressed & (BTN_CIRCLE | BTN_CROSS)) { go(ST_MAIN); return; }
    draw_title("CONTROLS");
    static const char *rows[][2] = {
        {"LEFT STICK", "MOVE"}, {"RIGHT STICK", "LOOK"}, {"R", "FIRE"}, {"L", "AIM DOWN SIGHTS"},
        {"SQUARE", "RELOAD"}, {"TRIANGLE", "SWITCH WEAPON"}, {"CROSS", "JUMP"}, {"CIRCLE", "CROUCH"},
        {"UP / REAR TOUCH", "SPRINT"}, {"LEFT / TOUCH", "FRAG GRENADE"}, {"RIGHT / TOUCH", "KNIFE"},
        {"DOWN", "USE KILLSTREAK"}, {"SELECT (HOLD)", "SCOREBOARD"}, {"START", "PAUSE"}};
    for (int i = 0; i < 14; i++) {
        int col = i / 7, row = i % 7;
        int x = 24 + col * 225, y = 82 + row * 22;
        r_text_shadow(x, y, rows[i][0], YELLOW, 1);
        r_text_shadow(x, y + 9, rows[i][1], WHITE, 1);
    }
    r_text(24, SCR_H - 30, "KILLSTREAKS: 3 KILLS = UAV, 5 KILLS = AIRSTRIKE", GREY, 1);
    r_text(24, SCR_H - 14, "O BACK", GREY, 1);
}

static void menu_pause(const Input *in) {
    Item it[4] = {{"RESUME", "", 1}, {"SETTINGS", "", 1}, {"RESTART", "", 1}, {"QUIT TO MENU", "", 1}};
    nav(in, 4, it);
    if ((in->pressed & BTN_START) || (in->pressed & BTN_CIRCLE)) { state = ST_PLAY; return; }
    if (in->pressed & BTN_CROSS) {
        if (sel == 0) { state = ST_PLAY; return; }
        if (sel == 1) { prev_state = ST_PAUSE; state = ST_SETTINGS; sel = 0; return; }
        if (sel == 2) { MatchConfig c = g_game.cfg; audio_reset_voices(); game_start(&c); state = ST_PLAY; return; }
        if (sel == 3) { world_load(cfg.map); go(ST_MAIN); prev_state = ST_MAIN; return; }
    }
    r_text_shadow(24, 30, "PAUSED", WHITE, 3);
    draw_items(it, 4, 90);
}

int main(void) {
    if (!plat_init()) return 1;
    settings_load();
    r_init();
    world_load(MAP_DOCKYARD);
    double last = plat_time();
    float fps_acc = 0;
    int fps_frames = 0;
    Input in;
    while (running && !plat_should_quit()) {
        double now = plat_time();
        float dt = (float)(now - last);
        last = now;
        if (dt > 0.1f) dt = 0.1f;
        menu_t += dt;
        fps_acc += dt;
        fps_frames++;
        if (fps_acc > 0.5f) { g_game.fps = fps_frames / fps_acc; fps_acc = 0; fps_frames = 0; }
        plat_poll(&in);
        double t0 = plat_time();
        if (state == ST_PLAY) {
            if (in.pressed & BTN_START) {
                if (g_game.cfg.mode == MODE_TRAINING && g_game.train_done) { world_load(cfg.map); go(ST_TRAINING); }
                else { state = ST_PAUSE; sel = 0; }
            }
            if (g_game.over && g_game.over_t > 1.5f && (in.pressed & BTN_CROSS)) { world_load(cfg.map); go(ST_MAIN); }
            if (state == ST_PLAY) game_update(&in, dt);
            game_draw();
        } else if (state == ST_PAUSE) {
            game_draw();
            r_darken(140);
            menu_pause(&in);
        } else if (state == ST_SETTINGS && prev_state == ST_PAUSE) {
            game_draw();
            r_darken(160);
            menu_settings(&in);
        } else {
            draw_backdrop(menu_t);
            switch (state) {
            case ST_MAIN: menu_main(&in); break;
            case ST_SETUP: menu_setup(&in); break;
            case ST_TRAINING: menu_training(&in); break;
            case ST_SETTINGS: menu_settings(&in); break;
            case ST_CONTROLS: menu_controls(&in); break;
            }
        }
        g_game.frame_ms = (float)((plat_time() - t0) * 1000.0);
        plat_present(g_fb);
    }
    settings_save();
    plat_shutdown();
    return 0;
}
