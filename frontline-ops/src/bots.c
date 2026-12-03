/* Bot AI: roam via grid pathfinding, spot enemies, aim with human-like
 * reaction time / turn speed / error, burst fire, strafe, hunt last known position. */
#include "game.h"

enum { BS_ROAM, BS_COMBAT, BS_HUNT };

typedef struct { float react, turn, err, head, view, burst; } DiffParams;
static const DiffParams DP[DIFF_COUNT] = {
    /* react  turn  err    head  view  burst */
    {0.80f, 2.6f, 0.10f, 0.05f, 24, 0.45f},   /* recruit */
    {0.50f, 4.2f, 0.065f, 0.15f, 34, 0.60f},  /* regular */
    {0.32f, 6.5f, 0.040f, 0.30f, 45, 0.75f},  /* hardened */
    {0.20f, 9.5f, 0.025f, 0.45f, 58, 0.90f},  /* veteran */
};

void bot_reset(Ent *e) {
    Bot *b = &e->bot;
    int home = b->dummy_home;
    memset(b, 0, sizeof(*b));
    b->dummy_home = home;
    b->target = -1;
    b->think_t = frand() * 0.3f;
    b->strafe_dir = rand() & 1 ? 1 : -1;
    b->grenade_cd = 5 + frand() * 10;
    b->stuck_pos = e->pos;
}

static float turn_to(float cur, float target, float maxstep) {
    float d = wrap_angle(target - cur);
    if (d > maxstep) d = maxstep;
    if (d < -maxstep) d = -maxstep;
    return wrap_angle(cur + d);
}

static void dummy_update(Ent *e, int idx, float dt) {
    Bot *b = &e->bot;
    float hx = (b->dummy_home % 64) + 0.5f;
    if (idx % 3 == 0) { ent_move(e, 0, 0, 0, dt); return; }   /* static target */
    if (b->target_x == 0) b->target_x = hx + 1.3f;
    float dx = b->target_x - e->pos.x;
    if (fabsf(dx) < 0.2f) b->target_x = (b->target_x > hx) ? hx - 1.3f : hx + 1.3f;
    e->yaw = M_PI;
    /* at yaw=pi the right vector is -x */
    ent_move(e, 0, dx > 0 ? -0.55f : 0.55f, 0, dt);
}

static void pick_roam_goal(Ent *e, int idx) {
    Game *g = &g_game;
    Bot *b = &e->bot;
    int gx, gz;
    if (b->state == BS_HUNT) {
        gx = (int)b->last_seen.x; gz = (int)b->last_seen.z;
    } else if (frand() < 0.55f) {
        /* drift toward a random enemy's area: keeps the action flowing */
        int tries = 0, k;
        do { k = rand() % g->nents; } while ((k == idx || !g->ents[k].alive || !is_enemy(e, &g->ents[k])) && ++tries < 12);
        gx = (int)g->ents[k].pos.x + (rand() % 7) - 3;
        gz = (int)g->ents[k].pos.z + (rand() % 7) - 3;
        if (world_solid_cell(gx, gz)) world_random_open(&gx, &gz);
    } else {
        world_random_open(&gx, &gz);
    }
    b->path_len = world_path((int)e->pos.x, (int)e->pos.z, gx, gz, b->path, PATH_MAX_LEN);
    b->path_i = 0;
}

void bot_update(Ent *e, int idx, float dt) {
    Game *g = &g_game;
    Bot *b = &e->bot;
    if (e->dummy) { dummy_update(e, idx, dt); return; }
    const DiffParams *d = &DP[g->cfg.difficulty];
    const WeaponDef *w = &g_weapons[e->wpn[e->cur]];
    V3 eye = ent_eye(e);

    /* ---- perception ---- */
    b->think_t -= dt;
    if (b->think_t <= 0) {
        b->think_t = 0.14f + frand() * 0.1f;
        int best = -1;
        float bd = 1e9f;
        for (int i = 0; i < g->nents; i++) {
            Ent *o = &g->ents[i];
            if (!o->active || !o->alive || !is_enemy(e, o)) continue;
            V3 c = vadd(o->pos, v3(0, 1.2f, 0));
            V3 dv = vsub(c, eye);
            float dist = vlen(dv);
            if (dist > d->view) continue;
            float ang = fabsf(wrap_angle(atan2f(dv.x, dv.z) - e->yaw));
            int heard = o->last_fired > g->time - 0.5f && dist < 28;
            int noticed = ang < 1.25f || dist < 4.5f || heard || i == b->target;
            if (!noticed) continue;
            if (!world_los(eye, c) && !world_los(eye, ent_eye(o))) {
                if (heard && b->state != BS_COMBAT) { b->last_seen = o->pos; b->last_seen_t = g->time; b->state = BS_HUNT; b->path_len = 0; }
                continue;
            }
            float score = dist + (i == b->target ? -6 : 0) + (ang > 1.25f ? 4 : 0);
            if (score < bd) { bd = score; best = i; }
        }
        if (best >= 0) {
            if (best != b->target) {
                b->react_t = d->react * (0.7f + frand() * 0.6f);
                b->aim_ex = frand2() * 0.28f;
                b->aim_ey = 0.05f + frand() * 0.12f;
                b->aim_head = frand() < d->head;
            }
            b->target = best;
            b->state = BS_COMBAT;
            b->last_seen = g->ents[best].pos;
            b->last_seen_t = g->time;
        } else {
            if (b->state == BS_COMBAT) { b->state = BS_HUNT; b->path_len = 0; }
            b->target = -1;
        }
    }

    float fwd = 0, strafe = 0;
    int jump = 0;
    b->grenade_cd -= dt;

    if (b->state == BS_COMBAT && b->target >= 0 && g->ents[b->target].alive) {
        Ent *t = &g->ents[b->target];
        float th = lerpf(1.8f, 1.25f, t->crouch_amt);
        V3 aimp = vadd(t->pos, v3(0, b->aim_head ? th - 0.2f : th * 0.6f, 0));
        V3 dv = vsub(aimp, eye);
        float dist = vlen(dv);
        /* aim error decays toward a small skill-based wobble */
        b->aim_ex -= b->aim_ex * fminf(1, dt * 2.2f);
        b->aim_ey -= b->aim_ey * fminf(1, dt * 2.2f);
        float wob = d->err * sinf(g->time * 3.1f + idx);
        float ty = atan2f(dv.x, dv.z) + b->aim_ex + wob / fmaxf(1, dist * 0.15f);
        float tp = asinf(clampf(dv.y / dist, -1, 1)) + b->aim_ey + d->err * 0.5f * cosf(g->time * 2.3f + idx);
        e->yaw = turn_to(e->yaw, ty, d->turn * dt);
        e->pitch += clampf(tp - e->pitch, -d->turn * 0.7f * dt, d->turn * 0.7f * dt);
        b->react_t -= dt;

        int want_ads = (w->type == WT_SNIPER || w->type == WT_DMR || dist > 14) && w->type != WT_MELEE && b->react_t < 0.2f;
        e->ads = clampf(e->ads + (want_ads ? 1 : -1) * dt / fmaxf(w->ads_time, 0.05f), 0, 1);

        b->strafe_t -= dt;
        if (b->strafe_t <= 0) {
            b->strafe_dir = rand() & 1 ? 1 : -1;
            b->strafe_t = 0.4f + frand() * 1.1f;
            e->crouch = g->cfg.difficulty >= DIFF_HARDENED && frand() < 0.2f;
            if (frand() < 0.08f * g->cfg.difficulty) jump = 1;
        }
        strafe = b->strafe_dir * (e->ads > 0.5f ? 0.5f : 0.9f);
        float ideal = 13;
        if (w->type == WT_SHOTGUN || w->type == WT_MELEE) ideal = 2.5f;
        else if (w->type == WT_SMG) ideal = 7;
        else if (w->type == WT_SNIPER) ideal = 24;
        float flat = sqrtf(dv.x * dv.x + dv.z * dv.z);
        if (flat > ideal + 3) fwd = 0.85f;
        else if (flat < ideal - 3) fwd = -0.5f;
        if (w->type == WT_MELEE) { fwd = 1; strafe *= 0.3f; e->sprint = flat > 4; }

        if (flat < 1.9f && fabsf(dv.y) < 1.2f) ent_melee(e, idx);

        float yerr = fabsf(wrap_angle(atan2f(dv.x, dv.z) - e->yaw));
        float tol = fmaxf(0.05f, 0.5f / fmaxf(dist, 1)) + 0.03f;
        if (b->react_t <= 0 && yerr < tol * 2.2f && w->type != WT_MELEE) {
            if (b->fire_pause_t > 0) {
                b->fire_pause_t -= dt;
                e->trigger_held = 0;
            } else {
                if (!w->automatic) e->trigger_held = 0;
                ent_fire(e, idx);
                b->fire_hold_t -= dt;
                if (!w->automatic) {
                    b->fire_pause_t = 60.0f / w->rpm + 0.1f + frand() * (0.5f - 0.3f * d->burst);
                } else if (b->fire_hold_t <= 0) {
                    b->fire_pause_t = 0.12f + frand() * 0.35f * (1.2f - d->burst);
                    b->fire_hold_t = 0.25f + frand() * 0.6f * d->burst;
                }
            }
        } else e->trigger_held = 0;
        /* switch to pistol instead of a long reload at close range */
        if (e->mag[e->cur] == 0 && dist < 10 && e->cur == 0 && e->wpn[1] != W_KNIFE && w->reload > 2.0f && frand() < 0.3f) ent_switch(e);
        e->sprint = w->type == WT_MELEE && flat > 4;
    } else {
        if (b->state == BS_COMBAT) { b->state = BS_HUNT; b->path_len = 0; }
        if (b->state == BS_HUNT && g->time - b->last_seen_t > 6) { b->state = BS_ROAM; b->path_len = 0; }
        e->ads = clampf(e->ads - dt * 4, 0, 1);
        e->trigger_held = 0;
        if (b->path_len == 0 || b->path_i >= b->path_len) {
            pick_roam_goal(e, idx);
            if (b->path_len == 0) { b->state = BS_ROAM; }
        }
        if (b->path_i < b->path_len) {
            /* look ahead to the furthest waypoint we can walk straight to */
            int wi = b->path_i;
            V3 wp = v3(b->path[wi][0] + 0.5f, 0, b->path[wi][1] + 0.5f);
            V3 dv = vsub(wp, e->pos);
            dv.y = 0;
            if (vlen(dv) < 0.5f) b->path_i++;
            float ty = atan2f(dv.x, dv.z);
            e->yaw = turn_to(e->yaw, ty, d->turn * 0.7f * dt + 2.0f * dt);
            e->pitch += (0 - e->pitch) * fminf(1, dt * 3);
            float err = fabsf(wrap_angle(ty - e->yaw));
            fwd = err < 0.6f ? 1.0f : 0.25f;
            e->sprint = b->state == BS_ROAM && (b->path_len - b->path_i) > 6 && err < 0.3f && e->reload_t <= 0;
            e->crouch = 0;
        }
        /* tactical reload */
        const WeaponDef *cw = &g_weapons[e->wpn[e->cur]];
        if (e->cur == 1 && e->wpn[1] != W_KNIFE && g->cfg.mode != MODE_GUNGAME) ent_switch(e);
        else if (cw->type != WT_MELEE && e->mag[e->cur] < cw->mag / 2) ent_reload(e);
        /* toss a grenade at the last known position */
        if (b->state == BS_HUNT && e->grenades > 0 && b->grenade_cd <= 0) {
            V3 dv = vsub(b->last_seen, e->pos);
            float dist = sqrtf(dv.x * dv.x + dv.z * dv.z);
            if (dist > 7 && dist < 18 && frand() < 0.3f) {
                e->yaw = atan2f(dv.x, dv.z);
                e->pitch = 0.15f + dist * 0.012f;
                throw_grenade(e, idx);
            }
            b->grenade_cd = 8 + frand() * 10;
        }
        /* stuck detection */
        b->stuck_t += dt;
        if (b->stuck_t > 1.2f) {
            if (vlen(vsub(e->pos, b->stuck_pos)) < 0.4f) { b->path_len = 0; jump = 1; }
            b->stuck_t = 0;
            b->stuck_pos = e->pos;
        }
    }
    ent_move(e, fwd, strafe, jump, dt);
}
