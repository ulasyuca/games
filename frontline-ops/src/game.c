#include "game.h"
#include "render.h"
#include <stdio.h>

Game g_game;
Settings g_settings = {1.0f, 1.0f, 0, 1, 8, 0, 0};

/*                  name        type      dmg  min  rFull rMin  pel  rpm  auto mag res  reload hip    ads    recoil fov  move  adsT head  sound */
const WeaponDef g_weapons[W_COUNT] = {
    {"COMBAT KNIFE", WT_MELEE,   150, 150,  2,   2,    1,  75,  0,   0,  0,  0,    0,     0,     0,     70, 1.08f, .1f, 1.0f, SND_KNIFE},
    {"P-9 PISTOL",   WT_PISTOL,   30,  18, 12,  30,    1, 420,  0,  12, 60, 1.4f, .035f, .008f, .020f, 55, 1.00f, .15f, 1.6f, SND_PISTOL},
    {"MAG REVOLVER", WT_PISTOL,   60,  40, 15,  40,    1, 160,  0,   6, 30, 2.2f, .040f, .006f, .060f, 50, 1.00f, .18f, 1.6f, SND_SNIPER},
    {"VEX-9 SMG",    WT_SMG,      24,  15, 10,  28,    1, 850,  1,  32,160, 1.9f, .030f, .012f, .012f, 58, 1.05f, .17f, 1.4f, SND_SMG},
    {"RK-7 RIFLE",   WT_AR,       30,  22, 22,  45,    1, 650,  1,  30,150, 2.2f, .045f, .006f, .014f, 50, 0.95f, .24f, 1.4f, SND_RIFLE},
    {"BRAKE-12",     WT_SHOTGUN,  18,   4,  6,  16,    8,  75,  0,   6, 36, 2.6f, .090f, .065f, .080f, 60, 1.00f, .20f, 1.2f, SND_SHOTGUN},
    {"HAMMER LMG",   WT_LMG,      32,  24, 25,  50,    1, 700,  1, 100,200, 4.5f, .060f, .009f, .013f, 50, 0.85f, .35f, 1.3f, SND_LMG},
    {"MARKSMAN DMR", WT_DMR,      52,  44, 40,  70,    1, 300,  0,  15, 75, 2.4f, .060f, .003f, .035f, 35, 0.92f, .30f, 1.8f, SND_RIFLE},
    {"LONGBOW .338", WT_SNIPER,  105,  98, 60, 120,    1,  48,  0,   5, 30, 3.0f, .120f, .000f, .090f, 18, 0.88f, .40f, 2.0f, SND_SNIPER},
};

static const int gg_ladder[] = {W_P9, W_MAG, W_VEX, W_RK7, W_BRAKE, W_HAMMER, W_MARKSMAN, W_LONGBOW, W_KNIFE};
#define GG_LEN 9

static const char *bot_names[] = {"RAVEN", "BISHOP", "KODIAK", "NOMAD", "TALON", "SABLE", "ATLAS", "ROOK",
                                  "VEGA", "JINX", "MOOSE", "HAVOC", "BLITZ", "ECHO", "SARGE", "DRIFT", "COBRA", "MAVERICK"};

static const float bot_dmg_scale[DIFF_COUNT] = {0.55f, 0.75f, 0.95f, 1.1f};

/* ---------------- settings ---------------- */
void settings_save(void) {
    FILE *f = fopen(plat_save_path(), "wb");
    if (!f) return;
    uint32_t magic = 0x464C4F31;   /* 'FLO1' */
    fwrite(&magic, 4, 1, f);
    fwrite(&g_settings, sizeof(g_settings), 1, f);
    fclose(f);
}

void settings_load(void) {
    FILE *f = fopen(plat_save_path(), "rb");
    if (!f) return;
    uint32_t magic = 0;
    Settings s;
    if (fread(&magic, 4, 1, f) == 1 && magic == 0x464C4F31 && fread(&s, sizeof(s), 1, f) == 1) {
        if (s.sens >= 0.2f && s.sens <= 3.0f) g_settings = s;
    }
    fclose(f);
}

/* ---------------- helpers ---------------- */
Ent *game_player(void) { return &g_game.ents[g_game.player]; }

int is_enemy(const Ent *a, const Ent *b) {
    if (a == b) return 0;
    if (g_game.cfg.mode == MODE_TDM || g_game.cfg.mode == MODE_TRAINING) return a->team != b->team;
    return 1;
}

static float ent_height(const Ent *e) { return lerpf(1.8f, 1.25f, e->crouch_amt); }
V3 ent_eye(const Ent *e) { return v3(e->pos.x, e->pos.y + ent_height(e) - 0.14f, e->pos.z); }

int game_mode_score_limit(int mode, int idx) {
    static const int ffa[3] = {10, 20, 30}, tdm[3] = {25, 50, 75};
    if (mode == MODE_TDM) return tdm[idx];
    if (mode == MODE_GUNGAME) return GG_LEN;
    return ffa[idx];
}
float game_time_limit(int idx) { static const float t[3] = {300, 600, 900}; return t[idx]; }

void feed_add(const char *s, uint32_t col) {
    Game *g = &g_game;
    for (int i = 4; i > 0; i--) g->feed[i] = g->feed[i - 1];
    strncpy(g->feed[0].text, s, 47);
    g->feed[0].text[47] = 0;
    g->feed[0].t = 5.0f;
    g->feed[0].col = col;
}

void popup_add(const char *s) {
    Game *g = &g_game;
    for (int i = 3; i > 0; i--) g->popups[i] = g->popups[i - 1];
    strncpy(g->popups[0].text, s, 23);
    g->popups[0].text[23] = 0;
    g->popups[0].t = 1.6f;
}

static void show_msg(const char *s) {
    strncpy(g_game.msg, s, 47);
    g_game.msg[47] = 0;
    g_game.msg_t = 2.5f;
}

void spawn_particles(V3 p, int n, uint32_t col, float speed, float life, float size, int grav) {
    Game *g = &g_game;
    for (int k = 0; k < n; k++) {
        Particle *pt = NULL;
        for (int i = 0; i < 256; i++) if (g->parts[i].life <= 0) { pt = &g->parts[i]; break; }
        if (!pt) return;
        pt->pos = p;
        pt->vel = vmul(vnorm(v3(frand2(), frand2() + 0.6f, frand2())), speed * (0.4f + frand() * 0.8f));
        pt->life = life * (0.6f + frand() * 0.6f);
        pt->size = size;
        pt->col = col;
        pt->gravity = grav;
    }
}

static void give_weapon(Ent *e, int slot, int w) {
    e->wpn[slot] = w;
    e->mag[slot] = g_weapons[w].mag;
    e->reserve[slot] = g_weapons[w].reserve;
}

static void loadout(Ent *e) {
    Game *g = &g_game;
    e->cur = 0;
    e->grenades = 1;
    if (g->cfg.mode == MODE_GUNGAME) {
        give_weapon(e, 0, gg_ladder[clampi(e->gg_level, 0, GG_LEN - 1)]);
        give_weapon(e, 1, W_KNIFE);
        e->grenades = 0;
    } else if (!e->is_bot) {
        give_weapon(e, 0, g->cfg.primary);
        give_weapon(e, 1, g->cfg.secondary);
        if (g->cfg.mode == MODE_TRAINING) e->grenades = 3;
    } else {
        static const int pool[] = {W_VEX, W_RK7, W_RK7, W_BRAKE, W_HAMMER, W_MARKSMAN, W_VEX, W_LONGBOW};
        give_weapon(e, 0, pool[rand() % 8]);
        give_weapon(e, 1, W_P9);
    }
}

/* choose the safest spawn point for e */
static void respawn(Ent *e) {
    Game *g = &g_game;
    World *w = &g_world;
    int list = 0;
    if (g->cfg.mode == MODE_TDM) list = e->team;
    if (w->nspawn[list] == 0) list = 0;
    float best = -1e9f;
    int bx = 2, bz = 2;
    if (e->dummy) {
        /* training targets appear on a random free stand */
        int tries = 0;
        for (;;) {
            int k = rand() % w->ntarget;
            bx = w->target[k][0]; bz = w->target[k][1];
            int busy = 0;
            for (int i = 0; i < g->nents; i++) {
                Ent *o = &g->ents[i];
                if (o != e && o->active && o->alive && o->dummy && (int)o->pos.x == bx && (int)o->pos.z == bz) busy = 1;
            }
            if (!busy || ++tries > 20) break;
        }
        e->bot.dummy_home = bz * 64 + bx;
    } else {
        for (int k = 0; k < w->nspawn[list]; k++) {
            int sx = w->spawn[list][k][0], sz = w->spawn[list][k][1];
            V3 sp = v3(sx + 0.5f, 0, sz + 0.5f);
            float mind = 40.0f;
            int seen = 0;
            for (int i = 0; i < g->nents; i++) {
                Ent *o = &g->ents[i];
                if (!o->active || !o->alive || o == e) continue;
                float d = vlen(vsub(o->pos, sp));
                if (is_enemy(e, o)) {
                    if (d < mind) mind = d;
                    if (d < 30 && world_los(ent_eye(o), v3(sp.x, 1.5f, sp.z))) seen = 1;
                } else if (d < 0.8f) mind -= 10;   /* occupied */
            }
            float score = mind + frand() * 6.0f - (seen ? 20.0f : 0.0f);
            if (score > best) { best = score; bx = sx; bz = sz; }
        }
    }
    e->pos = v3(bx + 0.5f, 0, bz + 0.5f);
    e->vel = v3(0, 0, 0);
    float cx = w->w * 0.5f, cz = w->h * 0.5f;
    e->yaw = atan2f(cx - e->pos.x, cz - e->pos.z);
    if (e->dummy) e->yaw = M_PI;   /* face the shooter */
    e->pitch = 0;
    e->health = 100;
    e->alive = 1;
    e->dead_t = 0;
    e->crouch = 0; e->crouch_amt = 0; e->sprint = 0;
    e->reload_t = 0; e->switch_t = 0; e->fire_cd = 0; e->ads = 0;
    e->regen_t = 10;
    e->spawn_prot = e->dummy ? 0 : 1.2f;
    memset(e->dmg_from, 0, sizeof(e->dmg_from));
    loadout(e);
    if (e->is_bot) bot_reset(e);
}

/* ---------------- match setup ---------------- */
void game_start(const MatchConfig *cfg) {
    Game *g = &g_game;
    memset(g, 0, sizeof(*g));
    g->cfg = *cfg;
    int mapid = cfg->mode == MODE_TRAINING ? MAP_RANGE : cfg->map;
    world_load(mapid);
    g->score_limit = game_mode_score_limit(cfg->mode, cfg->score_limit_idx);
    g->time_limit = cfg->mode == MODE_TRAINING ? 1e9f : game_time_limit(cfg->time_limit_idx);

    int nb = cfg->bots;
    if (cfg->mode == MODE_TDM) nb = nb * 2 + 1;   /* bots = team size */
    if (cfg->mode == MODE_TRAINING) nb = g_world.ntarget < 7 ? g_world.ntarget : 7;
    if (nb > MAX_ENTS - 1) nb = MAX_ENTS - 1;
    g->nents = nb + 1;
    g->player = 0;

    int name_off = rand() % 18;
    for (int i = 0; i < g->nents; i++) {
        Ent *e = &g->ents[i];
        memset(e, 0, sizeof(*e));
        e->active = 1;
        e->is_bot = i != 0;
        if (cfg->mode == MODE_TDM) e->team = (i % 2 == 0) ? 1 : 2;
        else if (cfg->mode == MODE_TRAINING) e->team = i == 0 ? 1 : 2;
        else e->team = 0;
        if (i == 0) strcpy(e->name, "YOU");
        else if (cfg->mode == MODE_TRAINING) snprintf(e->name, 16, "TARGET %d", i);
        else strcpy(e->name, bot_names[(name_off + i) % 18]);
        e->dummy = cfg->mode == MODE_TRAINING && i != 0;
        if (e->team == 1) e->color = RGB(64, 96, 150);
        else if (e->team == 2) e->color = RGB(150, 62, 52);
        else {
            static const uint32_t ffa_cols[8] = {RGB(150, 62, 52), RGB(120, 110, 60), RGB(90, 70, 110), RGB(140, 90, 50),
                                                 RGB(70, 110, 90), RGB(150, 120, 90), RGB(100, 60, 60), RGB(80, 90, 70)};
            e->color = i == 0 ? RGB(64, 96, 150) : ffa_cols[i % 8];
        }
        if (e->dummy) e->color = RGB(200, 170, 70);
    }
    for (int i = 0; i < g->nents; i++) respawn(&g->ents[i]);
    if (cfg->mode == MODE_TRAINING) {
        Ent *p = game_player();
        p->pos = v3(g_world.w * 0.5f, 0, 4.5f);
        p->yaw = 0;
        g->countdown = cfg->train_kind == TRAIN_CHALLENGE ? 3.0f : 0;
        show_msg(cfg->train_kind == TRAIN_CHALLENGE ? "CHALLENGE: DESTROY 20 TARGETS" : "SELECT: CYCLE WEAPONS");
    } else {
        static const char *mn[] = {"FREE FOR ALL", "TEAM DEATHMATCH", "GUN GAME"};
        show_msg(mn[cfg->mode]);
    }
}

/* ---------------- combat ---------------- */
static int ray_sphere(V3 o, V3 d, V3 c, float r, float *t) {
    V3 oc = vsub(o, c);
    float b = vdot(oc, d), cc = vdot(oc, oc) - r * r;
    float disc = b * b - cc;
    if (disc < 0) return 0;
    float s = -b - sqrtf(disc);
    if (s < 0) return 0;
    *t = s;
    return 1;
}

static int ray_aabb(V3 o, V3 d, V3 mn, V3 mx, float *t) {
    float t0 = 0, t1 = 1e9f;
    float oo[3] = {o.x, o.y, o.z}, dd[3] = {d.x, d.y, d.z}, a[3] = {mn.x, mn.y, mn.z}, b[3] = {mx.x, mx.y, mx.z};
    for (int i = 0; i < 3; i++) {
        if (fabsf(dd[i]) < 1e-8f) {
            if (oo[i] < a[i] || oo[i] > b[i]) return 0;
        } else {
            float inv = 1.0f / dd[i];
            float ta = (a[i] - oo[i]) * inv, tb = (b[i] - oo[i]) * inv;
            if (ta > tb) { float s = ta; ta = tb; tb = s; }
            if (ta > t0) t0 = ta;
            if (tb < t1) t1 = tb;
            if (t0 > t1) return 0;
        }
    }
    *t = t0;
    return 1;
}

/* returns hit distance, 0/1 head */
static int ray_ent(V3 o, V3 d, const Ent *e, float *t, int *head) {
    float h = ent_height(e);
    float th;
    int hit = 0;
    float best = 1e9f;
    V3 hc = v3(e->pos.x + sinf(e->yaw) * 0.04f, e->pos.y + h - 0.2f, e->pos.z + cosf(e->yaw) * 0.04f);
    if (ray_sphere(o, d, hc, 0.19f, &th)) { best = th; *head = 1; hit = 1; }
    if (ray_aabb(o, d, v3(e->pos.x - 0.3f, e->pos.y, e->pos.z - 0.3f), v3(e->pos.x + 0.3f, e->pos.y + h - 0.36f, e->pos.z + 0.3f), &th)) {
        if (th < best) { best = th; *head = 0; hit = 1; }
    }
    *t = best;
    return hit;
}

static const char *weapon_tag(int w) { return w < 0 ? "AIRSTRIKE" : (w == 99 ? "FRAG" : g_weapons[w].name); }

static void check_win(void) {
    Game *g = &g_game;
    if (g->over || g->cfg.mode == MODE_TRAINING) return;
    if (g->cfg.mode == MODE_TDM) {
        for (int t = 1; t <= 2; t++)
            if (g->team_score[t] >= g->score_limit) { g->over = 1; g->winner_team = t; }
    } else if (g->cfg.mode == MODE_FFA) {
        for (int i = 0; i < g->nents; i++)
            if (g->ents[i].kills >= g->score_limit) { g->over = 1; g->winner = i; }
    } else {
        for (int i = 0; i < g->nents; i++)
            if (g->ents[i].gg_level >= GG_LEN) { g->over = 1; g->winner = i; }
    }
    if (g->over) snd_play(SND_STREAK, 1, 0);
}

static void kill_ent(Ent *v, int ai, int wpn, int head) {
    Game *g = &g_game;
    int vi = (int)(v - g->ents);
    Ent *a = ai >= 0 ? &g->ents[ai] : NULL;
    v->alive = 0;
    v->dead_t = 0;
    v->respawn_t = v->dummy ? 0.8f : 3.0f;
    v->deaths++;
    v->streak = 0;
    v->health = 0;
    char buf[64];
    uint32_t fcol = RGB(230, 230, 230);
    if (a && a != v) {
        a->kills++;
        a->streak++;
        a->score += head ? 150 : 100;
        if (head) a->headshots++;
        if (ai == g->player) fcol = RGB(255, 220, 90);
        else if (vi == g->player) fcol = RGB(255, 110, 100);
        snprintf(buf, sizeof(buf), "%s [%s%s] %s", a->name, weapon_tag(wpn), head ? " HS" : "", v->name);
        if (g->cfg.mode == MODE_TDM) g->team_score[a->team]++;
        if (g->cfg.mode == MODE_GUNGAME) {
            if (wpn == W_KNIFE && a->gg_level < GG_LEN - 1) {
                if (v->gg_level > 0) v->gg_level--;
                if (vi == g->player) show_msg("HUMILIATED! DEMOTED");
                if (ai == g->player) popup_add("HUMILIATION");
            }
            a->gg_level++;
            if (a->gg_level < GG_LEN) {
                give_weapon(a, 0, gg_ladder[a->gg_level]);
                a->cur = 0; a->reload_t = 0; a->switch_t = 0.4f;
                if (ai == g->player) {
                    char m[40];
                    snprintf(m, 40, "%s", g_weapons[gg_ladder[a->gg_level]].name);
                    show_msg(m);
                    snd_play(SND_SELECT, 0.8f, 0);
                }
            }
        }
        if (ai == g->player) {
            g->hitmarker_kill = 1;
            popup_add(head ? "HEADSHOT +150" : "KILL +100");
            snd_play(SND_KILL, 0.8f, 0);
            if (g->cfg.mode == MODE_TRAINING) {
                g->train_kills++;
                if (head) g->train_heads++;
            }
            if (g->cfg.mode != MODE_GUNGAME && g->cfg.mode != MODE_TRAINING) {
                if (a->streak == 3) { g->streak_ready = 1; show_msg("UAV READY - PRESS DOWN"); snd_play(SND_STREAK, 0.8f, 0); }
                if (a->streak == 5) { g->streak_ready = 2; show_msg("AIRSTRIKE READY - PRESS DOWN"); snd_play(SND_STREAK, 0.8f, 0); }
                if (a->streak == 2) popup_add("DOUBLE KILL");
            }
        }
        /* assists */
        for (int i = 0; i < g->nents; i++) {
            if (i == ai || i == vi) continue;
            if (v->dmg_from[i] >= 25 && is_enemy(&g->ents[i], v)) {
                g->ents[i].assists++;
                g->ents[i].score += 50;
                if (i == g->player) popup_add("ASSIST +50");
            }
        }
    } else {
        snprintf(buf, sizeof(buf), "%s [%s]", v->name, wpn == 99 ? "SUICIDE" : weapon_tag(wpn));
        v->score -= 50;
    }
    if (g->cfg.mode != MODE_TRAINING) feed_add(buf, fcol);
    memset(v->dmg_from, 0, sizeof(v->dmg_from));
    spawn_particles(vadd(v->pos, v3(0, 1.0f, 0)), 8, RGB(140, 20, 20), 2.5f, 0.6f, 0.08f, 1);
    check_win();
}

static void apply_damage(Ent *v, int ai, float dmg, int head, int wpn, V3 from) {
    Game *g = &g_game;
    if (!v->alive || v->spawn_prot > 0 || g->over) return;
    Ent *a = ai >= 0 ? &g->ents[ai] : NULL;
    if (a && a->is_bot && !v->is_bot) dmg *= bot_dmg_scale[g->cfg.difficulty];
    if (a && a->dummy) return;
    v->health -= dmg;
    v->regen_t = 0;
    v->hurt_t = 1.0f;
    v->hurt_yaw = atan2f(from.x - v->pos.x, from.z - v->pos.z);
    if (ai >= 0 && ai < MAX_ENTS) { v->dmg_from[ai] += dmg; v->last_attacker = ai; }
    if (ai == g->player && v != a) {
        g->hitmarker_t = 0.25f;
        g->hitmarker_kill = 0;
        snd_play(head ? SND_HEADSHOT : SND_HIT, 0.7f, 0);
        if (g->cfg.mode == MODE_TRAINING) g->total_damage += dmg;
    }
    if (v == game_player()) {
        snd_play(SND_HURT, 0.6f, 0);
        g->shake = fmaxf(g->shake, 0.25f);
    }
    /* bots react to being shot */
    if (v->is_bot && a && !v->dummy) {
        v->bot.last_seen = a->pos;
        v->bot.last_seen_t = g->time;
        if (v->bot.target < 0) v->bot.react_t = 0.2f;
    }
    if (v->health <= 0) kill_ent(v, ai, wpn, head);
}

void ent_reload(Ent *e) {
    const WeaponDef *w = &g_weapons[e->wpn[e->cur]];
    if (w->type == WT_MELEE || e->reload_t > 0 || e->mag[e->cur] >= w->mag || e->reserve[e->cur] <= 0) return;
    e->reload_t = w->reload;
    e->ads = 0;
    e->sprint = 0;
    if (!e->is_bot) snd_play(SND_RELOAD, 0.7f, 0);
}

void ent_switch(Ent *e) {
    if (e->switch_t > 0) return;
    e->cur ^= 1;
    e->reload_t = 0;
    e->switch_t = 0.45f;
    e->ads = 0;
    if (!e->is_bot) snd_play(SND_SELECT, 0.5f, 0);
}

void ent_melee(Ent *e, int idx) {
    Game *g = &g_game;
    if (e->melee_t > 0 || !e->alive) return;
    e->melee_t = 0.75f;
    e->sprint = 0;
    if (!e->is_bot) snd_play(SND_KNIFE, 0.8f, 0);
    else snd_play_at(SND_KNIFE, e->pos, 0.6f);
    V3 f = v3(sinf(e->yaw), 0, cosf(e->yaw));
    int best = -1;
    float bd = 2.4f;
    for (int i = 0; i < g->nents; i++) {
        Ent *o = &g->ents[i];
        if (!o->active || !o->alive || !is_enemy(e, o)) continue;
        V3 d = vsub(o->pos, e->pos);
        d.y = 0;
        float dist = vlen(d);
        if (dist > bd || fabsf(o->pos.y - e->pos.y) > 1.2f) continue;
        if (dist > 0.3f && vdot(vmul(d, 1.0f / dist), f) < 0.7f) continue;
        if (!world_los(ent_eye(e), ent_eye(o))) continue;
        best = i; bd = dist;
    }
    if (best >= 0) {
        Ent *o = &g->ents[best];
        /* lunge */
        V3 d = vsub(o->pos, e->pos);
        d.y = 0;
        int og;
        if (vlen(d) > 0.9f) e->pos = world_move(e->pos, vmul(vnorm(d), vlen(d) - 0.8f), 0.3f, 1.8f, &og, NULL);
        spawn_particles(vadd(o->pos, v3(0, 1.2f, 0)), 6, RGB(150, 20, 20), 2.0f, 0.4f, 0.07f, 1);
        apply_damage(o, idx, 150, 0, W_KNIFE, e->pos);
    }
}

void ent_fire(Ent *e, int idx) {
    Game *g = &g_game;
    int wid = e->wpn[e->cur];
    const WeaponDef *w = &g_weapons[wid];
    if (!e->alive || e->switch_t > 0 || g->over) return;
    if (w->type == WT_MELEE) {
        if (!(e->trigger_held && !w->automatic)) ent_melee(e, idx);
        e->trigger_held = 1;
        return;
    }
    if (e->reload_t > 0 || e->melee_t > 0.35f) return;
    if (e->fire_cd > 0) return;
    if (!w->automatic && e->trigger_held) return;
    e->trigger_held = 1;
    if (e->mag[e->cur] <= 0) {
        if (!e->is_bot) snd_play(SND_EMPTY, 0.6f, 0);
        e->fire_cd = 0.25f;
        ent_reload(e);
        return;
    }
    e->fire_cd = 60.0f / w->rpm;
    e->mag[e->cur]--;
    e->sprint = 0;
    e->last_fired = g->time;
    if (g->cfg.mode == MODE_TRAINING && !e->is_bot) {
        g->train_shots++;
        if (g->cfg.train_kind == TRAIN_FREE) e->reserve[e->cur] = w->reserve;
        if (g->cfg.train_kind == TRAIN_CHALLENGE && !g->train_started) g->train_started = 1;
    }

    float spread = lerpf(w->hip_spread, w->ads_spread, e->ads) + e->bloom;
    float hspeed = sqrtf(e->vel.x * e->vel.x + e->vel.z * e->vel.z);
    spread += hspeed * 0.004f * (1.0f - e->ads * 0.7f);
    if (!e->on_ground) spread += 0.04f;
    spread *= lerpf(1.0f, 0.8f, e->crouch_amt);
    if (e->is_bot) spread += lerpf(0.035f, 0.005f, g->cfg.difficulty / 3.0f);
    e->bloom = fminf(e->bloom + w->hip_spread * 0.18f * (1.0f - e->ads), 0.06f);

    V3 eye = ent_eye(e);
    float aim_yaw = e->yaw, aim_pitch = e->pitch;
    int hit_any = 0;
    for (int p = 0; p < w->pellets; p++) {
        float ang = frand() * 2 * M_PI, rad = spread * sqrtf(frand());
        V3 d = dir_from(aim_yaw + cosf(ang) * rad, aim_pitch + sinf(ang) * rad);
        V3 n;
        float wd = world_raycast(eye, d, 150.0f, &n);
        int hi = -1, hh = 0;
        float ht = wd;
        for (int i = 0; i < g->nents; i++) {
            Ent *o = &g->ents[i];
            if (o == e || !o->active || !o->alive) continue;
            if (!is_enemy(e, o)) continue;   /* no friendly fire; bullets pass teammates */
            float t; int head;
            if (ray_ent(eye, d, o, &t, &head) && t < ht) { ht = t; hi = i; hh = head; }
        }
        V3 hp = vadd(eye, vmul(d, ht));
        if (hi >= 0) {
            float fall = clampf((ht - w->range_full) / (w->range_min - w->range_full + 0.01f), 0, 1);
            float dmg = lerpf(w->dmg, w->dmg_min, fall);
            if (hh) dmg *= w->head_mult;
            spawn_particles(hp, 3, RGB(160, 24, 24), 1.5f, 0.35f, 0.06f, 1);
            apply_damage(&g->ents[hi], idx, dmg, hh, wid, eye);
            hit_any = 1;
        } else if (ht < 150) {
            uint32_t dc = hp.y < 0.05f ? RGB(120, 110, 90) : RGB(170, 165, 150);
            spawn_particles(vadd(hp, vmul(n, 0.05f)), w->pellets > 1 ? 1 : 3, dc, 1.2f, 0.4f, 0.05f, 1);
        }
        if (p < 2) {
            for (int i = 0; i < 32; i++)
                if (g->tracers[i].life <= 0) {
                    V3 muzzle = vadd(eye, vadd(vmul(dir_from(e->yaw, e->pitch), 0.6f), v3(0, -0.12f, 0)));
                    if (!e->is_bot) muzzle = vadd(muzzle, vmul(v3(cosf(e->yaw), 0, -sinf(e->yaw)), 0.15f * (1 - e->ads)));
                    g->tracers[i].a = muzzle;
                    g->tracers[i].b = hp;
                    g->tracers[i].life = 0.06f;
                    break;
                }
        }
    }
    if (g->cfg.mode == MODE_TRAINING && idx == g->player && hit_any) g->train_hits++;
    if (!e->is_bot) {
        snd_play(w->sound, 0.9f, 0);
        float k = w->recoil * (1.0f - 0.35f * e->ads) * lerpf(1.0f, 0.75f, e->crouch_amt);
        e->pitch += k * 0.4f;
        e->recoil_x += k * 0.4f;   /* accumulated climb, partly recovered after firing stops */
        e->yaw += frand2() * k * 0.25f;
        e->recoil_y += k * 0.6f;
        g->muzzle_t = 0.05f;
        if (w->type == WT_SNIPER || w->type == WT_SHOTGUN) g->shake = fmaxf(g->shake, 0.08f);
    } else {
        snd_play_at(w->sound, e->pos, 0.9f);
    }
    if (e->mag[e->cur] == 0 && e->reserve[e->cur] > 0) {
        /* auto-reload after the last round */
        e->fire_cd = fmaxf(e->fire_cd, 0.15f);
    }
}

void throw_grenade(Ent *e, int idx) {
    Game *g = &g_game;
    if (e->grenades <= 0 || !e->alive) return;
    for (int i = 0; i < 16; i++) {
        Grenade *gr = &g->gren[i];
        if (gr->active) continue;
        e->grenades--;
        gr->active = 1;
        gr->owner = idx;
        V3 f = dir_from(e->yaw, e->pitch + 0.25f);
        gr->pos = vadd(ent_eye(e), vmul(f, 0.4f));
        gr->vel = vadd(vmul(f, 13.0f), vmul(e->vel, 0.5f));
        gr->fuse = 2.6f;
        if (!e->is_bot) snd_play(SND_THROW, 0.7f, 0);
        return;
    }
}

static void explode(V3 p, int owner, float radius, float maxdmg, int wtag) {
    Game *g = &g_game;
    snd_play_at(SND_EXPLODE, p, 1.2f);
    spawn_particles(vadd(p, v3(0, 0.3f, 0)), 24, RGB(255, 170, 60), 6.0f, 0.5f, 0.25f, 0);
    spawn_particles(vadd(p, v3(0, 0.3f, 0)), 16, RGB(70, 70, 70), 3.0f, 1.2f, 0.4f, 0);
    float pd = vlen(vsub(game_player()->pos, p));
    if (pd < 18) g->shake = fmaxf(g->shake, 0.6f * (1 - pd / 18));
    for (int i = 0; i < g->nents; i++) {
        Ent *o = &g->ents[i];
        if (!o->active || !o->alive) continue;
        V3 c = vadd(o->pos, v3(0, 0.9f, 0));
        float d = vlen(vsub(c, p));
        if (d > radius) continue;
        if (!world_los(vadd(p, v3(0, 0.3f, 0)), c)) continue;
        int self = i == owner;
        if (!self && owner >= 0 && !is_enemy(&g->ents[owner], o)) continue;
        float dmg = maxdmg * (1.0f - d / radius) + 10;
        if (self) dmg *= 0.5f;
        apply_damage(o, owner, dmg, 0, self ? 99 : wtag, p);
    }
}

/* ---------------- movement ---------------- */
void ent_move(Ent *e, float fwd, float strafe, int jump, float dt) {
    const WeaponDef *w = &g_weapons[e->wpn[e->cur]];
    float speed = 4.3f * w->move_mult;
    if (e->sprint) speed = 6.7f;
    speed *= lerpf(1.0f, 0.55f, e->ads);
    speed *= lerpf(1.0f, 0.5f, e->crouch_amt);
    V3 f = v3(sinf(e->yaw), 0, cosf(e->yaw)), r = v3(cosf(e->yaw), 0, -sinf(e->yaw));
    V3 wish = vadd(vmul(f, fwd), vmul(r, strafe));
    float wl = vlen(wish);
    if (wl > 1) wish = vmul(wish, 1.0f / wl);
    wish = vmul(wish, speed);
    float acc = e->on_ground ? 14.0f : 3.0f;
    float k = fminf(1.0f, acc * dt);
    e->vel.x += (wish.x - e->vel.x) * k;
    e->vel.z += (wish.z - e->vel.z) * k;
    if (jump && e->on_ground) {
        e->vel.y = 6.0f;
        e->on_ground = 0;
        e->crouch = 0;
    }
    e->vel.y -= 17.0f * dt;
    e->pos = world_move(e->pos, vmul(e->vel, dt), 0.3f, ent_height(e), &e->on_ground, &e->vel.y);
    float hs = sqrtf(e->vel.x * e->vel.x + e->vel.z * e->vel.z);
    if (e->on_ground) e->walk_phase += hs * dt * 2.2f;
    e->crouch_amt += ((e->crouch ? 1.0f : 0.0f) - e->crouch_amt) * fminf(1, dt * 10);
}

/* push entities apart so they don't overlap */
static void separate(void) {
    Game *g = &g_game;
    for (int i = 0; i < g->nents; i++)
        for (int j = i + 1; j < g->nents; j++) {
            Ent *a = &g->ents[i], *b = &g->ents[j];
            if (!a->alive || !b->alive) continue;
            V3 d = vsub(b->pos, a->pos);
            d.y = 0;
            float l = vlen(d);
            if (l < 0.6f && l > 1e-4f && fabsf(a->pos.y - b->pos.y) < 1.5f) {
                V3 push = vmul(d, (0.6f - l) * 0.5f / l);
                int og;
                b->pos = world_move(b->pos, push, 0.3f, 1.8f, &og, NULL);
                a->pos = world_move(a->pos, vmul(push, -1), 0.3f, 1.8f, &og, NULL);
            }
        }
}

/* ---------------- player control ---------------- */
static float stick(float v) {
    float a = fabsf(v);
    if (a < 0.16f) return 0;
    a = (a - 0.16f) / 0.84f;
    if (a > 1) a = 1;
    return v < 0 ? -a : a;
}

static void player_control(const Input *in, float dt) {
    Game *g = &g_game;
    Ent *e = game_player();
    if (!e->alive) return;
    if (g->cfg.mode == MODE_TRAINING && g->countdown > 0) return;
    const WeaponDef *w = &g_weapons[e->wpn[e->cur]];

    float mx = stick(in->lx), my = stick(in->ly);
    float lx = stick(in->rx), ly = stick(in->ry);
    /* response curve */
    float clx = lx * (0.35f + 0.65f * fabsf(lx)), cly = ly * (0.35f + 0.65f * fabsf(ly));

    /* ADS */
    int want_ads = (in->buttons & BTN_L) && e->reload_t <= 0 && e->switch_t <= 0 && w->type != WT_MELEE;
    float ads_prev = e->ads;
    e->ads += (want_ads ? 1.0f : -1.0f) * dt / fmaxf(w->ads_time, 0.05f);
    e->ads = clampf(e->ads, 0, 1);
    if (want_ads) e->sprint = 0;

    /* aim assist: find enemy closest to crosshair */
    float turn_mult = 1.0f;
    if (g_settings.aim_assist) {
        V3 eye = ent_eye(e);
        float best = 0.12f;
        float by = 0, bp = 0;
        int found = 0;
        for (int i = 0; i < g->nents; i++) {
            Ent *o = &g->ents[i];
            if (!o->alive || !is_enemy(e, o)) continue;
            V3 c = vadd(o->pos, v3(0, ent_height(o) * 0.68f, 0));
            V3 d = vsub(c, eye);
            float dist = vlen(d);
            if (dist > 60) continue;
            float ty = atan2f(d.x, d.z), tp = asinf(d.y / dist);
            float ey = wrap_angle(ty - e->yaw), ep = tp - e->pitch;
            float err = sqrtf(ey * ey + ep * ep);
            float lim = fmaxf(0.05f, 0.9f / dist);
            if (err < best && err < lim * 1.6f && world_los(eye, c)) { best = err; by = ey; bp = ep; found = 1; }
        }
        if (found) {
            turn_mult = 0.55f;
            if (ads_prev < 0.05f && want_ads && best < 0.14f) {   /* ADS snap */
                e->yaw += by * 0.85f;
                e->pitch += bp * 0.85f;
            }
            /* gentle pull while ADS */
            if (e->ads > 0.5f) { e->yaw += by * fminf(1, dt * 2.5f); e->pitch += bp * fminf(1, dt * 2.5f); }
        }
    }

    float fovk = lerpf(1.0f, w->ads_fov / 70.0f, e->ads);
    float sens = g_settings.sens * lerpf(1.0f, g_settings.ads_sens, e->ads);
    e->yaw += clx * 3.0f * sens * fovk * turn_mult * dt;
    e->pitch -= cly * 2.1f * sens * fovk * turn_mult * dt * (g_settings.invert_y ? -1 : 1);
    e->pitch = clampf(e->pitch, -1.35f, 1.35f);
    e->yaw = wrap_angle(e->yaw);

    /* sprint: d-pad up toggles, rear touch holds */
    if (in->pressed & BTN_UP) e->sprint = !e->sprint;
    if (in->back_touch) e->sprint = 1;
    if (my > -0.4f) e->sprint = 0;   /* only forward */
    if (e->sprint) e->crouch = 0;

    if (in->pressed & BTN_CIRCLE) e->crouch = !e->crouch;
    int jump = (in->pressed & BTN_CROSS) != 0;
    ent_move(e, -my, mx, jump, dt);

    /* fire */
    if (in->buttons & BTN_R) {
        if (e->sprint) { e->sprint = 0; e->fire_cd = fmaxf(e->fire_cd, 0.12f); }
        else ent_fire(e, g->player);
    } else e->trigger_held = 0;

    if (in->pressed & BTN_SQUARE) ent_reload(e);
    if (in->pressed & BTN_TRIANGLE) ent_switch(e);
    if (in->pressed & BTN_RIGHT) ent_melee(e, g->player);
    if (in->pressed & BTN_LEFT) throw_grenade(e, g->player);
    /* touch buttons (bottom-left of the front screen) */
    if (in->touch_tap) {
        if (in->tap_x < 60 && in->tap_y > 190 && in->tap_y < 230) throw_grenade(e, g->player);
        else if (in->tap_x < 60 && in->tap_y >= 230) ent_melee(e, g->player);
        else if (in->tap_x > 420 && in->tap_y < 60) ent_switch(e);
    }
    if ((in->pressed & BTN_DOWN) && g->streak_ready) {
        if (g->streak_ready == 1) {
            g->uav_t = 30;
            show_msg("UAV ONLINE");
        } else {
            int n = 0;
            for (int i = 0; i < g->nents && n < 3; i++) {
                Ent *o = &g->ents[i];
                if (o->alive && is_enemy(e, o)) g->airstrike_pos[n++] = o->pos;
            }
            g->airstrike_pending = n;
            g->airstrike_t = 2.0f;
            show_msg("AIRSTRIKE INBOUND");
        }
        snd_play(SND_STREAK, 0.9f, 0);
        g->streak_ready = 0;
    }
    if (g->cfg.mode == MODE_TRAINING && (in->pressed & BTN_SELECT)) {
        int nw = e->wpn[0] + 1;
        if (nw >= W_COUNT) nw = W_P9;
        give_weapon(e, 0, nw);
        e->cur = 0; e->switch_t = 0.3f; e->reload_t = 0;
        show_msg(g_weapons[nw].name);
        snd_play(SND_SELECT, 0.6f, 0);
    }
}

/* ---------------- per-entity timers ---------------- */
static void ent_tick(Ent *e, float dt) {
    Game *g = &g_game;
    if (!e->alive) {
        e->dead_t += dt;
        e->respawn_t -= dt;
        if (e->respawn_t <= 0 && !g->over) {
            if (g->cfg.mode == MODE_TRAINING && g->cfg.train_kind == TRAIN_CHALLENGE && g->train_done) return;
            respawn(e);
        }
        return;
    }
    e->fire_cd -= dt;
    e->melee_t -= dt;
    e->switch_t -= dt;
    e->spawn_prot -= dt;
    if (e->reload_t > 0) {
        e->reload_t -= dt;
        if (e->reload_t <= 0) {
            const WeaponDef *w = &g_weapons[e->wpn[e->cur]];
            int need = w->mag - e->mag[e->cur];
            int take = need < e->reserve[e->cur] ? need : e->reserve[e->cur];
            e->mag[e->cur] += take;
            e->reserve[e->cur] -= take;
            if (g->cfg.mode == MODE_GUNGAME || (g->cfg.mode == MODE_TRAINING && !e->is_bot)) e->reserve[e->cur] = w->reserve;
        }
    }
    if (e->mag[e->cur] == 0 && e->reload_t <= 0 && e->fire_cd <= 0 && g_weapons[e->wpn[e->cur]].type != WT_MELEE) ent_reload(e);
    e->regen_t += dt;
    if (e->regen_t > 4.0f && e->health < 100) e->health = fminf(100, e->health + 45 * dt);
    e->bloom -= e->bloom * fminf(1, 6 * dt);
    e->recoil_y -= e->recoil_y * fminf(1, 10 * dt);
    if (g->time - e->last_fired > 0.12f && e->recoil_x > 0) {
        float r = fminf(e->recoil_x, e->recoil_x * 6 * dt + 0.002f);
        e->pitch -= r * 0.7f;
        e->recoil_x -= r;
    }
    e->hurt_t -= dt * 0.8f;
}

static void update_effects(float dt) {
    Game *g = &g_game;
    for (int i = 0; i < 256; i++) {
        Particle *p = &g->parts[i];
        if (p->life <= 0) continue;
        p->life -= dt;
        if (p->gravity) p->vel.y -= 9.0f * dt;
        else p->vel = vmul(p->vel, 1.0f - fminf(1, 2.5f * dt));
        p->pos = vadd(p->pos, vmul(p->vel, dt));
        if (p->pos.y < 0) { p->pos.y = 0; p->vel = v3(0, 0, 0); }
    }
    for (int i = 0; i < 32; i++) g->tracers[i].life -= dt;
    for (int i = 0; i < 5; i++) g->feed[i].t -= dt;
    for (int i = 0; i < 4; i++) g->popups[i].t -= dt;
    g->hitmarker_t -= dt;
    g->muzzle_t -= dt;
    g->msg_t -= dt;
    g->shake -= dt;
    if (g->shake < 0) g->shake = 0;
}

static void update_grenades(float dt) {
    Game *g = &g_game;
    for (int i = 0; i < 16; i++) {
        Grenade *gr = &g->gren[i];
        if (!gr->active) continue;
        gr->fuse -= dt;
        gr->vel.y -= 17.0f * dt;
        V3 np = vadd(gr->pos, vmul(gr->vel, dt));
        if (world_height_at(np.x, np.z) > np.y) {
            /* bounce off whichever axis is blocked */
            if (world_height_at(np.x, gr->pos.z) > np.y) gr->vel.x = -gr->vel.x * 0.45f;
            if (world_height_at(gr->pos.x, np.z) > np.y) gr->vel.z = -gr->vel.z * 0.45f;
            if (world_height_at(gr->pos.x, gr->pos.z) > np.y && gr->vel.y < 0) {   /* landed on top */
                np.y = world_height_at(gr->pos.x, gr->pos.z) + 0.08f;
                gr->vel.y = -gr->vel.y * 0.3f;
                gr->vel.x *= 0.7f; gr->vel.z *= 0.7f;
            }
            np = vadd(gr->pos, v3(0, np.y - gr->pos.y, 0));
        }
        if (np.y < 0.08f) {
            np.y = 0.08f;
            gr->vel.y = -gr->vel.y * 0.35f;
            gr->vel.x *= 0.7f; gr->vel.z *= 0.7f;
        }
        gr->pos = np;
        if (gr->fuse <= 0) {
            gr->active = 0;
            explode(gr->pos, gr->owner, 6.5f, 150, 99);
        }
    }
    if (g->airstrike_pending > 0) {
        g->airstrike_t -= dt;
        if (g->airstrike_t <= 0) {
            for (int k = 0; k < g->airstrike_pending; k++) explode(g->airstrike_pos[k], g->player, 5.5f, 180, -1);
            g->airstrike_pending = 0;
        }
    }
}

void game_update(const Input *in, float dt) {
    Game *g = &g_game;
    if (dt > 0.1f) dt = 0.1f;
    update_effects(dt);
    if (g->over) { g->over_t += dt; return; }
    g->show_scores = (in->buttons & BTN_SELECT) && g->cfg.mode != MODE_TRAINING;

    if (g->cfg.mode == MODE_TRAINING && g->cfg.train_kind == TRAIN_CHALLENGE) {
        if (g->countdown > 0) {
            float before = g->countdown;
            g->countdown -= dt;
            if ((int)before != (int)g->countdown || g->countdown <= 0) snd_play(SND_BLIP, 0.7f, 0);
            if (g->countdown <= 0) g->train_started = 1;
        }
        if (g->train_started && !g->train_done) {
            g->train_time += dt;
            if (g->train_kills >= 20) {
                g->train_done = 1;
                snd_play(SND_STREAK, 1, 0);
                if (g_settings.best_challenge <= 0 || g->train_time < g_settings.best_challenge) {
                    g_settings.best_challenge = g->train_time;
                    settings_save();
                    show_msg("NEW BEST TIME!");
                }
            }
        }
    }

    g->time += dt;
    if (g->uav_t > 0) g->uav_t -= dt;
    player_control(in, dt);
    for (int i = 0; i < g->nents; i++) {
        Ent *e = &g->ents[i];
        if (!e->active) continue;
        if (e->is_bot && e->alive) bot_update(e, i, dt);
        ent_tick(e, dt);
    }
    separate();
    update_grenades(dt);
    if (g->time >= g->time_limit && !g->over) {
        g->over = 1;
        if (g->cfg.mode == MODE_TDM) g->winner_team = g->team_score[1] == g->team_score[2] ? 0 : (g->team_score[1] > g->team_score[2] ? 1 : 2);
        else {
            int best = 0;
            for (int i = 1; i < g->nents; i++) {
                int a = g->cfg.mode == MODE_GUNGAME ? g->ents[i].gg_level : g->ents[i].kills;
                int b = g->cfg.mode == MODE_GUNGAME ? g->ents[best].gg_level : g->ents[best].kills;
                if (a > b) best = i;
            }
            g->winner = best;
        }
    }
}
