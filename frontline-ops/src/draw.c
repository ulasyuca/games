#include "game.h"
#include "render.h"

static uint32_t darker(uint32_t c, int pct) {
    return RGB(COL_R(c) * pct / 100, COL_G(c) * pct / 100, COL_B(c) * pct / 100);
}

/* ---- soldier model ---- */
typedef struct { V3 base, R, U, F; } Frame;

static V3 fpt(const Frame *f, V3 l) {
    return vadd(f->base, vadd(vmul(f->R, l.x), vadd(vmul(f->U, l.y), vmul(f->F, l.z))));
}

/* part rotated around the frame's right axis by angle s about a pivot */
static void part(const Frame *f, V3 pivot, V3 off, V3 half, float s, uint32_t col) {
    float cs = cosf(s), sn = sinf(s);
    V3 U2 = vadd(vmul(f->U, cs), vmul(f->F, sn));
    V3 F2 = vsub(vmul(f->F, cs), vmul(f->U, sn));
    V3 c = vadd(fpt(f, pivot), vadd(vmul(f->R, off.x), vadd(vmul(U2, off.y), vmul(F2, off.z))));
    r_obox(c, vmul(f->R, half.x), vmul(U2, half.y), vmul(F2, half.z), col);
}

static void draw_soldier(const Ent *e) {
    if (!e->alive && e->dead_t > 3.2f) return;
    Frame fr;
    float y = e->yaw;
    fr.base = e->pos;
    fr.R = v3(cosf(y), 0, -sinf(y));
    V3 U = v3(0, 1, 0), F = v3(sinf(y), 0, cosf(y));
    float fall = e->alive ? 0 : fminf(e->dead_t * 3.0f, 1.45f);
    fr.U = vsub(vmul(U, cosf(fall)), vmul(F, sinf(fall)));
    fr.F = vadd(vmul(F, cosf(fall)), vmul(U, sinf(fall)));
    if (!e->alive && e->dead_t > 2.4f) fr.base.y -= (e->dead_t - 2.4f) * 0.6f;

    float c = e->crouch_amt;
    float legH = 0.86f * (1.0f - c * 0.42f);
    float hs = sqrtf(e->vel.x * e->vel.x + e->vel.z * e->vel.z);
    float swing = e->alive ? sinf(e->walk_phase) * clampf(hs / 4.0f, 0, 1) * 0.65f : 0;
    uint32_t body = e->color, pants = darker(e->color, 70), gear = darker(e->color, 55);
    uint32_t skin = RGB(196, 156, 124), metal = RGB(44, 46, 50), boots = RGB(40, 36, 32);

    /* legs */
    for (int s = -1; s <= 1; s += 2) {
        float sw = swing * s - c * 0.9f;
        part(&fr, v3(0.12f * s, legH, 0), v3(0, -legH * 0.5f, 0), v3(0.1f, legH * 0.5f, 0.11f), sw, pants);
        part(&fr, v3(0.12f * s, legH, 0), v3(0, -legH + 0.05f, 0.04f), v3(0.1f, 0.06f, 0.15f), sw, boots);
    }
    float lean = c * 0.25f;
    V3 hip = v3(0, legH, 0);
    /* torso + vest */
    part(&fr, hip, v3(0, 0.33f, 0), v3(0.23f, 0.33f, 0.14f), lean, body);
    part(&fr, hip, v3(0, 0.36f, 0.02f), v3(0.24f, 0.2f, 0.15f), lean, gear);
    /* head + helmet */
    part(&fr, hip, v3(0, 0.8f, 0.02f), v3(0.12f, 0.13f, 0.12f), lean, skin);
    part(&fr, hip, v3(0, 0.92f, 0.0f), v3(0.145f, 0.06f, 0.15f), lean, darker(body, 80));
    /* arms + weapon, pitched with aim */
    float ap = e->alive ? -e->pitch : 0;
    V3 sh = v3(0, legH + 0.55f - lean * 0.1f, 0.05f);
    part(&fr, sh, v3(0.2f, -0.05f, 0.18f), v3(0.065f, 0.065f, 0.2f), ap, body);
    part(&fr, sh, v3(-0.12f, -0.07f, 0.3f), v3(0.065f, 0.065f, 0.24f), ap, body);
    const WeaponDef *w = &g_weapons[e->wpn[e->cur]];
    float glen = w->type == WT_SNIPER ? 0.5f : (w->type == WT_PISTOL ? 0.14f : (w->type == WT_SMG ? 0.26f : 0.38f));
    if (w->type != WT_MELEE) part(&fr, sh, v3(0.06f, -0.02f, 0.35f + glen * 0.5f), v3(0.04f, 0.06f, glen), ap, metal);
    if (e->spawn_prot > 0 && e->alive) {
        V3 top = vadd(e->pos, v3(0, 2.1f, 0));
        r_particle(top, 0.12f, RGB(255, 255, 255));
    }
}

/* ---- first-person weapon (view space) ---- */
static void vbox(V3 c, float hx, float hy, float hz, uint32_t col) {
    r_obox(c, v3(hx, 0, 0), v3(0, hy, 0), v3(0, 0, hz), col);
}

static void draw_viewmodel(const Ent *e, float t) {
    Game *g = &g_game;
    const WeaponDef *w = &g_weapons[e->wpn[e->cur]];
    if (w->type == WT_SNIPER && e->ads > 0.85f) return;
    float a = e->ads;
    int hide_rear = a > 0.55f;
    float hs = sqrtf(e->vel.x * e->vel.x + e->vel.z * e->vel.z);
    float bob = clampf(hs / 5.0f, 0, 1) * (1 - a * 0.85f);
    float rh0 = w->type == WT_PISTOL ? 0.025f : (w->type == WT_LMG ? 0.04f : 0.03f);
    /* when aiming, line the top of the receiver up just under the screen centre */
    float ads_y = w->type == WT_PISTOL ? -(rh0 + 0.014f) : -(rh0 + 0.018f);
    V3 p = v3(lerpf(0.12f, 0.0f, a), lerpf(-0.13f, ads_y, a), lerpf(0.36f, 0.46f, a));
    p.x += sinf(e->walk_phase * 0.5f) * 0.012f * bob;
    p.y += fabsf(cosf(e->walk_phase * 0.5f)) * 0.012f * bob + sinf(t * 1.6f) * 0.003f * (1 - a);
    p.z -= e->recoil_y * 0.6f;
    p.y += e->recoil_y * 0.15f;
    if (e->sprint) { p.x -= 0.04f; p.y -= 0.06f; p.z -= 0.04f; }
    if (e->reload_t > 0) {
        float k = 1.0f - e->reload_t / w->reload;
        p.y -= sinf(k * M_PI) * 0.12f;
        p.x -= sinf(k * M_PI) * 0.03f;
    }
    if (e->switch_t > 0) p.y -= e->switch_t * 0.5f;
    uint32_t metal = RGB(72, 74, 80), poly = RGB(94, 90, 80), skin = RGB(196, 156, 124), glove = RGB(52, 50, 44);
    uint32_t sleeve = darker(e->color, 85);
    int melee_anim = e->melee_t > 0.35f;
    if (w->type == WT_MELEE || melee_anim) {
        float k = melee_anim ? sinf((0.75f - e->melee_t) / 0.4f * M_PI) : 0;
        V3 kp = v3(0.12f - k * 0.1f, -0.13f + k * 0.03f, 0.3f + k * 0.2f);
        vbox(vadd(kp, v3(0, 0, -0.02f)), 0.016f, 0.022f, 0.05f, RGB(30, 30, 30));
        vbox(vadd(kp, v3(0, 0.008f, 0.1f)), 0.004f, 0.02f, 0.07f, RGB(190, 192, 198));
        vbox(vadd(kp, v3(0.01f, -0.02f, -0.05f)), 0.04f, 0.04f, 0.06f, glove);
        vbox(vadd(kp, v3(0.03f, -0.04f, -0.2f)), 0.045f, 0.045f, 0.13f, sleeve);
        if (w->type == WT_MELEE) return;
        p.y -= 0.2f;
    }
    float blen = 0.12f, rlen = 0.11f, stock = 0.1f, magh = 0.05f, rh = 0.03f;
    uint32_t body = metal;
    switch (w->type) {
    case WT_PISTOL: blen = 0.0f; rlen = 0.075f; stock = 0; magh = 0.0f; rh = 0.025f; break;
    case WT_SMG: blen = 0.05f; rlen = 0.09f; stock = 0.07f; magh = 0.07f; break;
    case WT_AR: blen = 0.12f; rlen = 0.12f; stock = 0.11f; magh = 0.06f; break;
    case WT_SHOTGUN: blen = 0.16f; rlen = 0.1f; stock = 0.12f; magh = 0; body = RGB(60, 50, 40); break;
    case WT_LMG: blen = 0.16f; rlen = 0.14f; stock = 0.12f; magh = 0.0f; rh = 0.04f; break;
    case WT_DMR: blen = 0.17f; rlen = 0.13f; stock = 0.12f; magh = 0.04f; body = RGB(88, 80, 62); break;
    case WT_SNIPER: blen = 0.22f; rlen = 0.14f; stock = 0.13f; magh = 0.03f; body = RGB(70, 76, 60); break;
    }
    /* receiver (shortened at the back while aiming so it doesn't fill the view) */
    if (hide_rear) vbox(vadd(p, v3(0, 0, rlen * 0.35f)), 0.022f, rh, rlen * 0.65f, body);
    else vbox(p, 0.024f, rh, rlen, body);
    /* barrel */
    if (blen > 0) vbox(vadd(p, v3(0, 0.008f, rlen + blen)), 0.009f, 0.009f, blen, metal);
    else vbox(vadd(p, v3(0, 0.0f, rlen + 0.01f)), 0.022f, 0.02f, 0.012f, metal);
    /* handguard / pump */
    if (w->type == WT_SHOTGUN) {
        float pump = e->fire_cd > 0 ? sinf(clampf(e->fire_cd / 0.8f, 0, 1) * M_PI) * 0.05f : 0;
        vbox(vadd(p, v3(0, -0.02f, rlen + 0.08f - pump)), 0.022f, 0.02f, 0.06f, RGB(110, 76, 44));
    } else if (w->type != WT_PISTOL) vbox(vadd(p, v3(0, 0.0f, rlen + 0.05f)), 0.022f, 0.022f, 0.05f, poly);
    /* stock */
    if (stock > 0 && !hide_rear) vbox(vadd(p, v3(0, -0.012f, -rlen - stock)), 0.018f, 0.03f, stock, w->type == WT_SHOTGUN ? RGB(110, 76, 44) : poly);
    /* magazine / box */
    if (magh > 0) vbox(vadd(p, v3(0, -rh - magh, 0.04f)), 0.014f, magh, 0.022f, metal);
    if (w->type == WT_LMG) vbox(vadd(p, v3(0.0f, -rh - 0.04f, 0.0f)), 0.035f, 0.04f, 0.045f, RGB(70, 76, 50));
    /* grip */
    vbox(vadd(p, v3(0, -rh - 0.03f, -rlen * 0.45f)), 0.014f, 0.035f, 0.018f, poly);
    /* sights */
    if (a > 0.6f && w->type != WT_PISTOL) {
        /* sight hidden while aiming: the HUD draws the reticle */
    } else if (w->type == WT_SNIPER || w->type == WT_DMR) {
        vbox(vadd(p, v3(0, rh + 0.028f, 0.0f)), 0.018f, 0.018f, 0.09f, RGB(40, 40, 44));
    } else if (w->type == WT_AR || w->type == WT_LMG || w->type == WT_SMG) {
        vbox(vadd(p, v3(0, rh + 0.02f, -0.02f)), 0.016f, 0.016f, 0.03f, RGB(30, 30, 32));
        vbox(vadd(p, v3(0, rh + 0.038f, -0.02f)), 0.012f, 0.003f, 0.003f, RGB(230, 40, 40));
    } else {
        vbox(vadd(p, v3(0, rh + 0.006f, rlen * 0.8f)), 0.003f, 0.006f, 0.003f, metal);
    }
    /* hands + sleeves */
    if (!hide_rear) {
        vbox(vadd(p, v3(0.01f, -rh - 0.04f, -rlen * 0.45f)), 0.03f, 0.03f, 0.035f, glove);
        vbox(vadd(p, v3(0.04f, -rh - 0.08f, -rlen * 0.45f - 0.14f)), 0.04f, 0.04f, 0.12f, sleeve);
    }
    if (w->type != WT_PISTOL) {
        float fz = w->type == WT_SHOTGUN ? rlen + 0.08f : rlen + 0.05f;
        vbox(vadd(p, v3(-0.01f, -rh - 0.03f, fz)), 0.03f, 0.025f, 0.035f, glove);
        vbox(vadd(p, v3(-0.07f, -rh - 0.08f, fz - 0.12f)), 0.04f, 0.04f, 0.13f, sleeve);
    } else {
        vbox(vadd(p, v3(-0.02f, -rh - 0.04f, -rlen * 0.4f)), 0.028f, 0.03f, 0.035f, glove);
    }
    (void)skin;
    /* muzzle flash */
    if (g->muzzle_t > 0) {
        V3 m = vadd(p, v3(0, 0.008f, rlen + blen * 2 + 0.025f));
        float s1 = 0.014f + frand() * 0.01f, s2 = s1 * 0.35f;
        float rot = frand() * 1.5f;
        for (int k = 0; k < 2; k++) {
            float an = rot + k * 1.5708f, cx = cosf(an), sy = sinf(an);
            V3 q[4] = {vadd(m, v3(cx * s1, sy * s1, 0)), vadd(m, v3(-sy * s2, cx * s2, 0)),
                       vadd(m, v3(-cx * s1, -sy * s1, 0)), vadd(m, v3(sy * s2, -cx * s2, 0))};
            r_poly(q, 4, k ? RGB(255, 240, 190) : RGB(255, 196, 90), v3(0, 0, 0));
        }
    }
}

void game_draw(void) {
    Game *g = &g_game;
    World *w = &g_world;
    Ent *p = game_player();
    V3 cam;
    float yaw, pitch;
    if (p->alive) {
        cam = ent_eye(p);
        yaw = p->yaw;
        pitch = p->pitch + p->recoil_y;
    } else {
        /* death cam: look at the killer */
        Ent *k = &g->ents[p->last_attacker];
        V3 tgt = (k != p && k->alive) ? ent_eye(k) : vadd(p->pos, v3(0, 0.5f, 0));
        float rise = fminf(p->dead_t, 1.0f);
        cam = vadd(p->pos, v3(0, 1.2f + rise * 1.6f, 0));
        V3 d = vsub(tgt, cam);
        yaw = atan2f(d.x, d.z);
        pitch = atan2f(d.y, sqrtf(d.x * d.x + d.z * d.z));
        cam = vsub(cam, vmul(dir_from(yaw, 0), rise * 1.5f));
        if (world_height_at(cam.x, cam.z) > cam.y) cam = vadd(p->pos, v3(0, 2.2f, 0));
    }
    if (g->shake > 0) { yaw += frand2() * g->shake * 0.03f; pitch += frand2() * g->shake * 0.03f; }
    const WeaponDef *wd = &g_weapons[p->wpn[p->cur]];
    float fov = lerpf(72.0f, wd->ads_fov, p->ads) + (p->sprint ? 5.0f : 0.0f);
    r_begin3d(cam, yaw, pitch, fov);
    r_set_fog(w->sky_hor, w->fog_s, w->fog_e);
    r_sky(w->sky_top, w->sky_hor, w->ground1);
    world_draw(cam);
    for (int i = 0; i < g->nents; i++) {
        Ent *e = &g->ents[i];
        if (!e->active || (i == g->player && e->alive)) continue;
        if (i == g->player && !e->alive && e->dead_t < 0.3f) continue;
        draw_soldier(e);
    }
    for (int i = 0; i < 16; i++)
        if (g->gren[i].active) {
            V3 q = g->gren[i].pos;
            r_aabb(vsub(q, v3(0.06f, 0.06f, 0.06f)), vadd(q, v3(0.06f, 0.06f, 0.06f)), RGB(60, 74, 50), 0x3F);
        }
    if (p->alive) {
        r_viewmodel_mode(1);
        draw_viewmodel(p, g->time);
        r_viewmodel_mode(0);
    }
    r_flush();
    for (int i = 0; i < 256; i++) {
        Particle *pt = &g->parts[i];
        if (pt->life > 0) r_particle(pt->pos, pt->size, pt->col);
    }
    for (int i = 0; i < 32; i++)
        if (g->tracers[i].life > 0) r_line3d(g->tracers[i].a, g->tracers[i].b, RGB(255, 236, 170));
    hud_draw();
}
