#include "game.h"
#include "render.h"
#include <stdio.h>

#define WHITE RGB(240, 240, 236)
#define YELLOW RGB(255, 214, 80)
#define RED RGB(230, 70, 60)
#define BLUE RGB(90, 150, 240)
#define GREY RGB(160, 160, 156)

uint32_t darker_hud(uint32_t c);

static void fmt_time(char *buf, float s) {
    if (s < 0) s = 0;
    int t = (int)s;
    sprintf(buf, "%d:%02d", t / 60, t % 60);
}

static void draw_crosshair(const Ent *p) {
    Game *g = &g_game;
    const WeaponDef *w = &g_weapons[p->wpn[p->cur]];
    int cx = SCR_W / 2, cy = SCR_H / 2;
    if (w->type == WT_SNIPER && p->ads > 0.85f) {
        /* scope overlay */
        int rad = 118;
        for (int y = 0; y < SCR_H; y++) {
            int dy = y - cy;
            int span = dy * dy < rad * rad ? (int)sqrtf((float)(rad * rad - dy * dy)) : -1;
            for (int x = 0; x < SCR_W; x++) {
                int dx = x - cx;
                if (span < 0 || dx < -span || dx > span) g_fb[y * SCR_W + x] = RGB(4, 4, 4);
            }
        }
        r_circle(cx, cy, rad, RGB(20, 20, 20));
        r_rect(cx - rad, cy, rad * 2, 1, RGB(10, 10, 10));
        r_rect(cx, cy - rad, 1, rad * 2, RGB(10, 10, 10));
        r_rect(cx - rad, cy - 1, rad - 20, 3, RGB(10, 10, 10));
        r_rect(cx + 20, cy - 1, rad - 20, 3, RGB(10, 10, 10));
        r_rect(cx - 1, cy + 20, 3, rad - 20, RGB(10, 10, 10));
        r_rect(cx, cy, 1, 1, RED);
        return;
    }
    if (p->ads > 0.6f && w->type != WT_PISTOL && w->type != WT_MELEE && p->reload_t <= 0) {
        /* reflex / scope reticle */
        int al = (int)(255 * clampf((p->ads - 0.6f) / 0.3f, 0, 1));
        if (w->type == WT_DMR) {
            r_line_a(cx - 6, cy + 6, cx, cy, RED, al); r_line_a(cx + 6, cy + 6, cx, cy, RED, al);
            r_rect_a(cx - 40, cy, 28, 1, RGB(20, 20, 20), al); r_rect_a(cx + 13, cy, 28, 1, RGB(20, 20, 20), al);
        } else {
            r_disc_a(cx, cy, 1, RED, al);
            r_rect_a(cx, cy, 1, 1, RGB(255, 120, 110), al);
            r_circle(cx, cy, 14, RGB(40, 40, 40));
        }
    } else if (p->sprint || p->reload_t > 0 || w->type == WT_MELEE) {
        if (w->type == WT_MELEE) r_rect(cx - 1, cy - 1, 2, 2, WHITE);
    } else if (p->ads < 0.6f) {
        float spread = lerpf(w->hip_spread, w->ads_spread, p->ads) + p->bloom;
        float hs = sqrtf(p->vel.x * p->vel.x + p->vel.z * p->vel.z);
        spread += hs * 0.004f;
        int gap = 3 + (int)(spread * 330);
        if (gap > 40) gap = 40;
        int al = (int)(255 * (1 - p->ads / 0.6f));
        uint32_t c = WHITE;
        /* enemy under crosshair turns it red */
        for (int i = 0; i < g->nents; i++) {
            Ent *e = &g->ents[i];
            if (!e->alive || !is_enemy(p, e)) continue;
            float sx, sy, z;
            if (!r_project(vadd(e->pos, v3(0, 1.1f, 0)), &sx, &sy, &z)) continue;
            float wpx = 0.35f * (SCR_W / 2) / (z * 0.73f);
            if (fabsf(sx - cx) < wpx && fabsf(sy - cy) < wpx * 2.6f && z < 60 && world_los(ent_eye(p), vadd(e->pos, v3(0, 1.1f, 0)))) {
                c = RED;
                r_text_center(cx, cy - 40, e->name, RED, 1);
                break;
            }
        }
        r_rect_a(cx - gap - 6, cy, 6, 1, c, al);
        r_rect_a(cx + gap + 1, cy, 6, 1, c, al);
        r_rect_a(cx, cy - gap - 6, 1, 6, c, al);
        r_rect_a(cx, cy + gap + 1, 1, 6, c, al);
        if (w->type == WT_SHOTGUN) r_circle(cx, cy, gap + 2, darker_hud(c));
    }
    if (g->hitmarker_t > 0) {
        uint32_t c = g->hitmarker_kill ? RED : WHITE;
        int o = 5, l = 5;
        r_line(cx - o, cy - o, cx - o - l, cy - o - l, c);
        r_line(cx + o, cy - o, cx + o + l, cy - o - l, c);
        r_line(cx - o, cy + o, cx - o - l, cy + o + l, c);
        r_line(cx + o, cy + o, cx + o + l, cy + o + l, c);
        r_line(cx - o + 1, cy - o, cx - o - l + 1, cy - o - l, c);
        r_line(cx + o - 1, cy - o, cx + o + l - 1, cy - o - l, c);
    }
}

uint32_t darker_hud(uint32_t c) { return RGB(COL_R(c) / 2, COL_G(c) / 2, COL_B(c) / 2); }

static void draw_minimap(const Ent *p) {
    Game *g = &g_game;
    World *w = &g_world;
    int mx = 6, my = 6, sz = 84, cx = mx + sz / 2, cy = my + sz / 2;
    float scale = 2.6f;
    r_rect_a(mx, my, sz, sz, RGB(20, 26, 22), 170);
    float cs = cosf(-p->yaw), sn = sinf(-p->yaw);
    int R = 17;
    int pcx = (int)p->pos.x, pcz = (int)p->pos.z;
    for (int z = pcz - R; z <= pcz + R; z++)
        for (int x = pcx - R; x <= pcx + R; x++) {
            if (x < 0 || z < 0 || x >= w->w || z >= w->h) continue;
            if (w->height[z][x] <= 0) continue;
            float dx = x + 0.5f - p->pos.x, dz = z + 0.5f - p->pos.z;
            /* rotate so the player faces up */
            float rx = dx * cs + dz * sn, rz = -dx * sn + dz * cs;
            int sx = cx + (int)(rx * scale), sy = cy - (int)(rz * scale);
            if (sx < mx + 1 || sy < my + 1 || sx > mx + sz - 4 || sy > my + sz - 4) continue;
            uint32_t col = w->height[z][x] > 2 ? RGB(150, 150, 140) : RGB(105, 105, 96);
            r_rect(sx - 1, sy - 1, 3, 3, col);
        }
    for (int i = 0; i < g->nents; i++) {
        Ent *e = &g->ents[i];
        if (!e->alive || i == g->player) continue;
        int enemy = is_enemy(p, e);
        int show = !enemy || g->uav_t > 0 || g->time - e->last_fired < 1.5f || g->cfg.mode == MODE_TRAINING;
        if (!show) continue;
        float dx = e->pos.x - p->pos.x, dz = e->pos.z - p->pos.z;
        float rx = dx * cs + dz * sn, rz = -dx * sn + dz * cs;
        int sx = cx + (int)(rx * scale), sy = cy - (int)(rz * scale);
        sx = clampi(sx, mx + 2, mx + sz - 4);
        sy = clampi(sy, my + 2, my + sz - 4);
        r_rect(sx - 1, sy - 1, 3, 3, enemy ? RED : BLUE);
    }
    /* player arrow */
    r_line(cx, cy - 4, cx - 3, cy + 3, YELLOW);
    r_line(cx, cy - 4, cx + 3, cy + 3, YELLOW);
    r_line(cx - 3, cy + 3, cx + 3, cy + 3, YELLOW);
    r_rect_outline(mx, my, sz, sz, RGB(120, 130, 120));
    if (g->uav_t > 0) r_text(mx + 2, my + sz + 2, "UAV", RED, 1);
}

static void draw_scoreboard(int y) {
    Game *g = &g_game;
    int order[MAX_ENTS], n = g->nents;
    for (int i = 0; i < n; i++) order[i] = i;
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++) {
            Ent *a = &g->ents[order[i]], *b = &g->ents[order[j]];
            int sa = g->cfg.mode == MODE_GUNGAME ? a->gg_level * 1000 + a->kills : a->score;
            int sb = g->cfg.mode == MODE_GUNGAME ? b->gg_level * 1000 + b->kills : b->score;
            if (g->cfg.mode == MODE_TDM && a->team != b->team) { sa = a->team == 1; sb = b->team == 1; }
            if (sb > sa) { int t = order[i]; order[i] = order[j]; order[j] = t; }
        }
    int x = 90, w = 300;
    r_rect_a(x, y, w, 20 + n * 14, RGB(10, 12, 14), 200);
    r_text(x + 8, y + 6, "PLAYER", GREY, 1);
    r_text(x + 150, y + 6, g->cfg.mode == MODE_GUNGAME ? "LVL" : "SCORE", GREY, 1);
    r_text(x + 200, y + 6, "K", GREY, 1);
    r_text(x + 230, y + 6, "D", GREY, 1);
    r_text(x + 260, y + 6, "A", GREY, 1);
    for (int k = 0; k < n; k++) {
        Ent *e = &g->ents[order[k]];
        int yy = y + 20 + k * 14;
        uint32_t c = order[k] == g->player ? YELLOW : WHITE;
        if (g->cfg.mode == MODE_TDM) r_rect(x + 2, yy - 1, 3, 10, e->team == 1 ? BLUE : RED);
        if (order[k] == g->player) r_rect_a(x + 6, yy - 2, w - 10, 12, RGB(255, 214, 80), 40);
        char b[24];
        r_text(x + 8, yy, e->name, c, 1);
        sprintf(b, "%d", g->cfg.mode == MODE_GUNGAME ? e->gg_level + 1 : e->score);
        r_text(x + 150, yy, b, c, 1);
        sprintf(b, "%d", e->kills); r_text(x + 200, yy, b, c, 1);
        sprintf(b, "%d", e->deaths); r_text(x + 230, yy, b, c, 1);
        sprintf(b, "%d", e->assists); r_text(x + 260, yy, b, c, 1);
    }
}

static void draw_training_hud(void) {
    Game *g = &g_game;
    char b[64], t[16];
    if (g->cfg.train_kind == TRAIN_CHALLENGE) {
        if (g->countdown > 0) {
            sprintf(b, "%d", (int)g->countdown + 1);
            r_text_center(SCR_W / 2, 80, b, YELLOW, 6);
        }
        fmt_time(t, g->train_time);
        sprintf(b, "TIME %s.%d", t, (int)(g->train_time * 10) % 10);
        r_text_center(SCR_W / 2, 6, b, WHITE, 2);
        sprintf(b, "TARGETS %d/20", g->train_kills);
        r_text_center(SCR_W / 2, 24, b, YELLOW, 1);
        if (g_settings.best_challenge > 0) {
            fmt_time(t, g_settings.best_challenge);
            sprintf(b, "BEST %s.%d", t, (int)(g_settings.best_challenge * 10) % 10);
            r_text_center(SCR_W / 2, 34, b, GREY, 1);
        }
        if (g->train_done) {
            r_rect_a(110, 70, 260, 110, RGB(10, 12, 14), 210);
            r_text_center(SCR_W / 2, 80, "CHALLENGE COMPLETE", YELLOW, 2);
            fmt_time(t, g->train_time);
            sprintf(b, "TIME: %s.%d", t, (int)(g->train_time * 10) % 10);
            r_text_center(SCR_W / 2, 104, b, WHITE, 1);
            sprintf(b, "ACCURACY: %d%%", g->train_shots ? g->train_hits * 100 / g->train_shots : 0);
            r_text_center(SCR_W / 2, 118, b, WHITE, 1);
            sprintf(b, "HEADSHOTS: %d", g->train_heads);
            r_text_center(SCR_W / 2, 132, b, WHITE, 1);
            r_text_center(SCR_W / 2, 156, "START: MENU", GREY, 1);
        }
    } else {
        sprintf(b, "SHOTS %d  HITS %d  ACC %d%%  KILLS %d", g->train_shots, g->train_hits,
                g->train_shots ? g->train_hits * 100 / g->train_shots : 0, g->train_kills);
        r_text_center(SCR_W / 2, 6, b, WHITE, 1);
        r_text_center(SCR_W / 2, 16, "SELECT: NEXT WEAPON", GREY, 1);
    }
}

void hud_draw(void) {
    Game *g = &g_game;
    Ent *p = game_player();
    char b[64];

    /* damage feedback */
    if (p->alive && p->health < 100) r_vignette(RGB(150, 10, 10), (100 - p->health) / 85.0f);
    if (p->alive && p->hurt_t > 0) {
        float rel = wrap_angle(p->hurt_yaw - p->yaw);
        int cx = SCR_W / 2, cy = SCR_H / 2;
        for (int k = -3; k <= 3; k++) {
            float a = rel + k * 0.06f;
            int x = cx + (int)(sinf(a) * 60), y = cy - (int)(cosf(a) * 60);
            r_disc_a(x, y, 3, RED, (int)(220 * fminf(p->hurt_t, 1)));
        }
    }
    if (p->alive) draw_crosshair(p);

    /* friendly markers */
    for (int i = 0; i < g->nents; i++) {
        Ent *e = &g->ents[i];
        if (i == g->player || !e->alive || is_enemy(p, e)) continue;
        float sx, sy, z;
        if (r_project(vadd(e->pos, v3(0, 2.15f, 0)), &sx, &sy, &z) && z < 50) {
            r_line((int)sx - 3, (int)sy - 3, (int)sx, (int)sy, BLUE);
            r_line((int)sx + 3, (int)sy - 3, (int)sx, (int)sy, BLUE);
            if (z < 15) r_text_center((int)sx, (int)sy - 12, e->name, BLUE, 1);
        }
    }

    draw_minimap(p);

    /* score / timer */
    if (g->cfg.mode == MODE_TRAINING) draw_training_hud();
    else {
        char t[16];
        fmt_time(t, g->time_limit - g->time);
        if (g->cfg.mode == MODE_TDM) {
            int my = p->team, en = 3 - my;
            sprintf(b, "%d", g->team_score[my]);
            r_rect_a(SCR_W / 2 - 70, 4, 140, 30, RGB(10, 12, 14), 150);
            r_text_right(SCR_W / 2 - 26, 8, b, BLUE, 2);
            sprintf(b, "%d", g->team_score[en]);
            r_text_shadow(SCR_W / 2 + 26, 8, b, RED, 2);
            r_text_center(SCR_W / 2, 10, t, WHITE, 1);
            sprintf(b, "FIRST TO %d", g->score_limit);
            r_text_center(SCR_W / 2, 24, b, GREY, 1);
        } else {
            int lead = -1;
            for (int i = 0; i < g->nents; i++) {
                if (i == g->player) continue;
                int s = g->cfg.mode == MODE_GUNGAME ? g->ents[i].gg_level : g->ents[i].kills;
                int ls = lead < 0 ? -1 : (g->cfg.mode == MODE_GUNGAME ? g->ents[lead].gg_level : g->ents[lead].kills);
                if (s > ls) lead = i;
            }
            r_rect_a(SCR_W / 2 - 80, 4, 160, 26, RGB(10, 12, 14), 150);
            if (g->cfg.mode == MODE_GUNGAME) {
                sprintf(b, "YOU %d/9", p->gg_level + 1);
                r_text_shadow(SCR_W / 2 - 74, 7, b, YELLOW, 1);
                if (lead >= 0) {
                    sprintf(b, "%s %d/9", g->ents[lead].name, g->ents[lead].gg_level + 1);
                    r_text_right(SCR_W / 2 + 74, 7, b, RED, 1);
                }
            } else {
                sprintf(b, "YOU %d", p->kills);
                r_text_shadow(SCR_W / 2 - 74, 7, b, YELLOW, 1);
                if (lead >= 0) {
                    sprintf(b, "%s %d", g->ents[lead].name, g->ents[lead].kills);
                    r_text_right(SCR_W / 2 + 74, 7, b, RED, 1);
                }
            }
            r_text_center(SCR_W / 2, 19, t, WHITE, 1);
        }
    }

    /* kill feed */
    for (int i = 0; i < 5 && !g->show_scores; i++) {
        FeedLine *f = &g->feed[i];
        if (f->t <= 0) continue;
        int w = r_text_w(f->text, 1);
        r_rect_a(SCR_W - w - 10, 38 + i * 11, w + 6, 10, RGB(0, 0, 0), 110);
        r_text(SCR_W - w - 7, 39 + i * 11, f->text, f->col, 1);
    }

    /* popups and messages */
    for (int i = 0; i < 4; i++) {
        Popup *pp = &g->popups[i];
        if (pp->t <= 0) continue;
        r_text_center(SCR_W / 2, SCR_H / 2 + 26 + i * 11 - (int)((1.6f - pp->t) * 6), pp->text, YELLOW, 1);
    }
    if (g->msg_t > 0) r_text_center(SCR_W / 2, 62, g->msg, WHITE, 2);

    /* weapon / ammo */
    if (p->alive) {
        const WeaponDef *w = &g_weapons[p->wpn[p->cur]];
        r_rect_a(SCR_W - 128, SCR_H - 46, 124, 42, RGB(10, 12, 14), 140);
        r_text_right(SCR_W - 8, SCR_H - 42, w->name, WHITE, 1);
        if (w->type != WT_MELEE) {
            sprintf(b, "%d", p->mag[p->cur]);
            uint32_t ac = p->mag[p->cur] <= w->mag / 4 ? RED : WHITE;
            int wx = r_text_w(b, 3);
            r_text_shadow(SCR_W - 64 - wx, SCR_H - 30, b, ac, 3);
            sprintf(b, "/ %d", p->reserve[p->cur]);
            r_text_shadow(SCR_W - 58, SCR_H - 20, b, GREY, 1);
            if (p->reload_t > 0) {
                float k = 1 - p->reload_t / w->reload;
                r_rect(SCR_W / 2 - 30, SCR_H / 2 + 20, 60, 3, RGB(40, 40, 40));
                r_rect(SCR_W / 2 - 30, SCR_H / 2 + 20, (int)(60 * k), 3, WHITE);
                r_text_center(SCR_W / 2, SCR_H / 2 + 26, "RELOADING", WHITE, 1);
            } else if (p->mag[p->cur] <= w->mag / 4 && p->reserve[p->cur] > 0) {
                r_text_center(SCR_W / 2, SCR_H / 2 + 22, "[SQUARE] RELOAD", RED, 1);
            } else if (p->mag[p->cur] == 0) {
                r_text_center(SCR_W / 2, SCR_H / 2 + 22, "NO AMMO", RED, 1);
            }
        }
        /* grenades */
        for (int i = 0; i < p->grenades; i++) r_rect(SCR_W - 122 + i * 8, SCR_H - 12, 5, 6, RGB(110, 140, 90));
        /* health bar */
        r_rect_a(SCR_W - 128, SCR_H - 3, 124, 2, RGB(0, 0, 0), 150);
        r_rect(SCR_W - 128, SCR_H - 3, (int)(124 * p->health / 100), 2, p->health < 40 ? RED : WHITE);
        /* touch buttons */
        r_rect_a(4, 196, 50, 30, RGB(10, 12, 14), 110);
        r_text(9, 207, "GRENADE", p->grenades ? WHITE : GREY, 1);
        r_rect_a(4, 232, 50, 30, RGB(10, 12, 14), 110);
        r_text(15, 243, "KNIFE", WHITE, 1);
        /* killstreak */
        if (g->streak_ready) {
            const char *s = g->streak_ready == 1 ? "UAV READY  [DOWN]" : "AIRSTRIKE  [DOWN]";
            r_text_right(SCR_W - 8, SCR_H - 58, s, YELLOW, 1);
        } else if (g->cfg.mode != MODE_GUNGAME && g->cfg.mode != MODE_TRAINING) {
            sprintf(b, "STREAK %d", p->streak);
            r_text_right(SCR_W - 8, SCR_H - 58, b, GREY, 1);
        }
        if (p->spawn_prot > 0) r_text_center(SCR_W / 2, SCR_H - 40, "SPAWN PROTECTION", GREY, 1);
    } else if (!g->over) {
        Ent *k = &g->ents[p->last_attacker];
        if (k != p) {
            sprintf(b, "KILLED BY %s", k->name);
            r_text_center(SCR_W / 2, SCR_H - 70, b, RED, 2);
        }
        sprintf(b, "RESPAWN IN %d", (int)p->respawn_t + 1);
        r_text_center(SCR_W / 2, SCR_H - 46, b, WHITE, 1);
    }

    if (g->show_scores) draw_scoreboard(46);
    if (g->over) {
        r_darken(110);
        const char *t;
        uint32_t c;
        if (g->cfg.mode == MODE_TDM) {
            if (g->winner_team == 0) { t = "DRAW"; c = WHITE; }
            else if (g->winner_team == p->team) { t = "VICTORY"; c = YELLOW; }
            else { t = "DEFEAT"; c = RED; }
        } else if (g->winner == g->player) { t = "VICTORY"; c = YELLOW; }
        else { t = "DEFEAT"; c = RED; }
        r_text_center(SCR_W / 2, 6, t, c, 4);
        if (g->cfg.mode != MODE_TDM && g->winner != g->player) {
            sprintf(b, "%s WINS THE MATCH", g->ents[g->winner].name);
            r_text_center(SCR_W / 2, 38, b, WHITE, 1);
        }
        draw_scoreboard(52);
        if (g->over_t > 1.5f) r_text_center(SCR_W / 2, SCR_H - 16, "PRESS X TO CONTINUE", WHITE, 1);
    }
    if (g_settings.show_fps) {
        sprintf(b, "%d FPS %.1fMS %d TRI", (int)(g->fps + 0.5f), g->frame_ms, g_tri_count);
        r_text(4, SCR_H - 9, b, YELLOW, 1);
    }
}
