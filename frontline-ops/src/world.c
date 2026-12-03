#include "world.h"
#include "render.h"
#include "maps.inc"

World g_world;
const char *g_map_names[MAP_COUNT] = {"DOCKYARD", "OUTPOST", "FACTORY", "FIRING RANGE"};

typedef struct { int x0, z0, x1, z1; float h; uint32_t col; } WBox;
static WBox boxes[1200];
static int nboxes;

static uint32_t shade_var(uint32_t c, int seed) {
    int v = ((seed * 2654435761u) >> 28) - 8;   /* -8..7 */
    return RGB(clampi(COL_R(c) + v, 0, 255), clampi(COL_G(c) + v, 0, 255), clampi(COL_B(c) + v, 0, 255));
}

void world_load(int id) {
    static const char **src[MAP_COUNT] = {map_dockyard, map_outpost, map_factory, map_range};
    const char **m = src[id];
    World *w = &g_world;
    memset(w, 0, sizeof(*w));
    w->name = g_map_names[id];
    int h = 0;
    while (m[h]) h++;
    w->h = h;
    w->w = (int)strlen(m[0]);

    uint32_t wallc = RGB(128, 124, 116), bldc = RGB(146, 122, 98);
    w->sky_top = RGB(70, 120, 190); w->sky_hor = RGB(178, 196, 214);
    w->ground1 = RGB(92, 94, 90); w->ground2 = RGB(84, 86, 83);
    w->fog_s = 14; w->fog_e = 46;
    if (id == MAP_OUTPOST) {
        bldc = RGB(196, 170, 126); wallc = RGB(176, 150, 112);
        w->sky_top = RGB(90, 140, 200); w->sky_hor = RGB(226, 208, 176);
        w->ground1 = RGB(190, 160, 110); w->ground2 = RGB(181, 152, 104);
    } else if (id == MAP_FACTORY) {
        bldc = RGB(108, 110, 122); wallc = RGB(96, 98, 106);
        w->sky_top = RGB(46, 52, 70); w->sky_hor = RGB(112, 116, 126);
        w->ground1 = RGB(74, 74, 78); w->ground2 = RGB(68, 68, 72);
        w->fog_s = 10; w->fog_e = 38;
    } else if (id == MAP_RANGE) {
        w->ground1 = RGB(98, 112, 80); w->ground2 = RGB(92, 105, 75);
        w->fog_s = 25; w->fog_e = 60;
    }
    const uint32_t contc[5] = {RGB(160, 54, 42), RGB(42, 92, 150), RGB(62, 120, 64), RGB(176, 124, 40), RGB(110, 110, 116)};

    for (int z = 0; z < h; z++)
        for (int x = 0; x < w->w; x++) {
            char c = m[z][x];
            w->cell[z][x] = c;
            float ht = 0;
            uint32_t col = 0;
            switch (c) {
            case '#': ht = 3.2f; col = wallc; break;
            case 'W': ht = 3.6f; col = bldc; break;
            case 'C': ht = 2.6f; col = 0; break;
            case 'c': ht = 0.9f; col = RGB(150, 108, 58); break;
            case 'b': ht = 1.05f; col = RGB(152, 152, 142); break;
            case 'p': ht = 3.6f; col = RGB(104, 102, 108); break;
            case 'A': w->spawn[1][w->nspawn[1]++][0] = x; w->spawn[1][w->nspawn[1] - 1][1] = z; break;
            case 'B': w->spawn[2][w->nspawn[2]++][0] = x; w->spawn[2][w->nspawn[2] - 1][1] = z; break;
            case 's': break;
            case 'T': if (w->ntarget < 32) { w->target[w->ntarget][0] = x; w->target[w->ntarget][1] = z; w->ntarget++; } break;
            default: break;
            }
            if (c == 'A' || c == 'B' || c == 's') {
                if (w->nspawn[0] < 64) { w->spawn[0][w->nspawn[0]][0] = x; w->spawn[0][w->nspawn[0]][1] = z; w->nspawn[0]++; }
            }
            w->height[z][x] = ht;
            w->color[z][x] = col;
        }
    /* containers: flood-fill components and give each one a color */
    static int comp[MAP_MAX][MAP_MAX];
    memset(comp, 0, sizeof(comp));
    int ncomp = 0;
    for (int z = 0; z < h; z++)
        for (int x = 0; x < w->w; x++) {
            if (w->cell[z][x] != 'C' || comp[z][x]) continue;
            ncomp++;
            static int stack[MAP_MAX * MAP_MAX][2];
            int sp = 0;
            stack[sp][0] = x; stack[sp][1] = z; sp++;
            comp[z][x] = ncomp;
            while (sp) {
                sp--;
                int cx = stack[sp][0], cz = stack[sp][1];
                w->color[cz][cx] = contc[(ncomp * 3 + id) % 5];
                static const int d4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (int k = 0; k < 4; k++) {
                    int nx = cx + d4[k][0], nz = cz + d4[k][1];
                    if (nx < 0 || nz < 0 || nx >= w->w || nz >= h) continue;
                    if (w->cell[nz][nx] == 'C' && !comp[nz][nx]) {
                        comp[nz][nx] = ncomp;
                        stack[sp][0] = nx; stack[sp][1] = nz; sp++;
                    }
                }
            }
        }
    /* greedy-merge solid cells into boxes */
    static uint8_t used[MAP_MAX][MAP_MAX];
    memset(used, 0, sizeof(used));
    nboxes = 0;
    for (int z = 0; z < h; z++)
        for (int x = 0; x < w->w; x++) {
            if (used[z][x] || w->height[z][x] <= 0) continue;
            float ht = w->height[z][x];
            uint32_t col = w->color[z][x];
            int x1 = x + 1;
            while (x1 < w->w && !used[z][x1] && w->height[z][x1] == ht && w->color[z][x1] == col) x1++;
            int z1 = z + 1;
            for (;;) {
                if (z1 >= h) break;
                int ok = 1;
                for (int xx = x; xx < x1; xx++)
                    if (used[z1][xx] || w->height[z1][xx] != ht || w->color[z1][xx] != col) { ok = 0; break; }
                if (!ok) break;
                z1++;
            }
            for (int zz = z; zz < z1; zz++)
                for (int xx = x; xx < x1; xx++) used[zz][xx] = 1;
            if (nboxes < 1200) {
                WBox *b = &boxes[nboxes++];
                b->x0 = x; b->z0 = z; b->x1 = x1; b->z1 = z1; b->h = ht;
                b->col = shade_var(col, x * 31 + z * 17);
            }
        }
}

void world_draw(V3 cam) {
    World *w = &g_world;
    (void)cam;
    /* floor tiles (2x2 cells, checker) */
    for (int z = 0; z < w->h; z += 2)
        for (int x = 0; x < w->w; x += 2) {
            uint32_t c = ((x + z) / 2) & 1 ? w->ground1 : w->ground2;
            r_aabb(v3((float)x, 0, (float)z), v3((float)(x + 2), 0, (float)(z + 2)), c, 1 << 3);
        }
    for (int i = 0; i < nboxes; i++) {
        WBox *b = &boxes[i];
        r_aabb(v3((float)b->x0, 0, (float)b->z0), v3((float)b->x1, b->h, (float)b->z1), b->col, 0x3F & ~(1 << 2));
        /* a darker trim stripe on tall walls gives a sense of scale */
        if (b->h > 3.0f)
            r_aabb(v3(b->x0 - 0.02f, 0, b->z0 - 0.02f), v3(b->x1 + 0.02f, 0.35f, b->z1 + 0.02f),
                   RGB(COL_R(b->col) * 3 / 4, COL_G(b->col) * 3 / 4, COL_B(b->col) * 3 / 4), 0x33);
    }
    /* training targets: draw stands */
    for (int i = 0; i < w->ntarget; i++) {
        float x = w->target[i][0] + 0.5f, z = w->target[i][1] + 0.5f;
        r_aabb(v3(x - 1.2f, 0, z + 0.6f), v3(x + 1.2f, 0.05f, z + 0.9f), RGB(200, 180, 60), 0x3B);
    }
}

int world_solid_cell(int cx, int cz) {
    if (cx < 0 || cz < 0 || cx >= g_world.w || cz >= g_world.h) return 1;
    return g_world.height[cz][cx] > 0;
}

float world_height_at(float x, float z) {
    int cx = (int)floorf(x), cz = (int)floorf(z);
    if (cx < 0 || cz < 0 || cx >= g_world.w || cz >= g_world.h) return 100.0f;
    return g_world.height[cz][cx];
}

float world_raycast(V3 o, V3 d, float maxd, V3 *normal) {
    V3 n = v3(0, 1, 0);
    float best = maxd;
    /* floor */
    if (d.y < -1e-6f) {
        float t = -o.y / d.y;
        if (t >= 0 && t < best) { best = t; n = v3(0, 1, 0); }
    }
    int cx = (int)floorf(o.x), cz = (int)floorf(o.z);
    int stx = d.x > 0 ? 1 : -1, stz = d.z > 0 ? 1 : -1;
    float tdx = fabsf(d.x) > 1e-7f ? fabsf(1.0f / d.x) : 1e30f;
    float tdz = fabsf(d.z) > 1e-7f ? fabsf(1.0f / d.z) : 1e30f;
    float tmx = fabsf(d.x) > 1e-7f ? ((d.x > 0 ? (cx + 1 - o.x) : (o.x - cx)) * tdx) : 1e30f;
    float tmz = fabsf(d.z) > 1e-7f ? ((d.z > 0 ? (cz + 1 - o.z) : (o.z - cz)) * tdz) : 1e30f;
    float tin = 0;
    int side = -1;
    for (int it = 0; it < 200; it++) {
        if (tin > best) break;
        float tout = tmx < tmz ? tmx : tmz;
        float h;
        if (cx < 0 || cz < 0 || cx >= g_world.w || cz >= g_world.h) h = 1000.0f;
        else h = g_world.height[cz][cx];
        if (h > 0) {
            float yin = o.y + d.y * tin;
            if (yin < h && tin > 0) {   /* entered through a side */
                if (tin < best) {
                    best = tin;
                    n = side == 0 ? v3((float)-stx, 0, 0) : v3(0, 0, (float)-stz);
                }
                break;
            }
            if (tin == 0 && yin < h) { best = 0; break; }   /* started inside */
            if (d.y < 0) {   /* coming down onto the top */
                float tt = (h - o.y) / d.y;
                if (tt >= tin && tt <= tout && tt < best) { best = tt; n = v3(0, 1, 0); break; }
            }
        }
        if (tmx < tmz) { tin = tmx; tmx += tdx; cx += stx; side = 0; }
        else { tin = tmz; tmz += tdz; cz += stz; side = 1; }
    }
    if (normal) *normal = n;
    return best;
}

int world_los(V3 a, V3 b) {
    V3 d = vsub(b, a);
    float len = vlen(d);
    if (len < 1e-4f) return 1;
    d = vmul(d, 1.0f / len);
    return world_raycast(a, d, len, NULL) >= len - 0.05f;
}

static int circle_hits_cell(float px, float pz, float r, int cx, int cz) {
    float nx = clampf(px, (float)cx, (float)cx + 1), nz = clampf(pz, (float)cz, (float)cz + 1);
    float dx = px - nx, dz = pz - nz;
    return dx * dx + dz * dz < r * r;
}

static int blocked(float px, float pz, float feet, float r) {
    int x0 = (int)floorf(px - r), x1 = (int)floorf(px + r);
    int z0 = (int)floorf(pz - r), z1 = (int)floorf(pz + r);
    for (int z = z0; z <= z1; z++)
        for (int x = x0; x <= x1; x++) {
            float h;
            if (x < 0 || z < 0 || x >= g_world.w || z >= g_world.h) h = 1000;
            else h = g_world.height[z][x];
            if (h > feet + 0.42f && circle_hits_cell(px, pz, r, x, z)) return 1;
        }
    return 0;
}

float world_ground_at(V3 p, float r) {
    float g = 0;
    int x0 = (int)floorf(p.x - r), x1 = (int)floorf(p.x + r);
    int z0 = (int)floorf(p.z - r), z1 = (int)floorf(p.z + r);
    for (int z = z0; z <= z1; z++)
        for (int x = x0; x <= x1; x++) {
            if (x < 0 || z < 0 || x >= g_world.w || z >= g_world.h) continue;
            float h = g_world.height[z][x];
            if (h > g && h <= p.y + 0.42f && circle_hits_cell(p.x, p.z, r * 0.9f, x, z)) g = h;
        }
    return g;
}

V3 world_move(V3 pos, V3 delta, float r, float h, int *on_ground, float *vy) {
    (void)h;
    /* sub-step so fast moves don't tunnel */
    int steps = (int)(fmaxf(fabsf(delta.x), fabsf(delta.z)) / 0.2f) + 1;
    V3 st = vmul(delta, 1.0f / steps);
    for (int i = 0; i < steps; i++) {
        float nx = pos.x + st.x;
        if (!blocked(nx, pos.z, pos.y, r)) pos.x = nx;
        float nz = pos.z + st.z;
        if (!blocked(pos.x, nz, pos.y, r)) pos.z = nz;
    }
    pos.y += delta.y;
    float g = world_ground_at(pos, r);
    *on_ground = 0;
    if (pos.y <= g) {
        pos.y = g;
        if (vy && *vy < 0) *vy = 0;
        *on_ground = 1;
    } else if (pos.y - g < 0.05f && vy && *vy <= 0) {
        *on_ground = 1;
    }
    return pos;
}

int world_path(int sx, int sz, int gx, int gz, int (*path)[2], int maxlen) {
    static int16_t prev[MAP_MAX * MAP_MAX];
    static int queue[MAP_MAX * MAP_MAX];
    World *w = &g_world;
    if (world_solid_cell(gx, gz) || world_solid_cell(sx, sz)) return 0;
    for (int i = 0; i < w->w * w->h; i++) prev[i] = -1;
    int qh = 0, qt = 0;
    int start = sz * w->w + sx, goal = gz * w->w + gx;
    queue[qt++] = start;
    prev[start] = (int16_t)start;
    static const int d8[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    while (qh < qt) {
        int cur = queue[qh++];
        if (cur == goal) break;
        int cx = cur % w->w, cz = cur / w->w;
        for (int k = 0; k < 8; k++) {
            int nx = cx + d8[k][0], nz = cz + d8[k][1];
            if (world_solid_cell(nx, nz)) continue;
            if (k >= 4 && (world_solid_cell(cx + d8[k][0], cz) || world_solid_cell(cx, cz + d8[k][1]))) continue;
            int ni = nz * w->w + nx;
            if (prev[ni] != -1) continue;
            prev[ni] = (int16_t)cur;
            queue[qt++] = ni;
        }
    }
    if (prev[goal] == -1) return 0;
    /* walk back */
    static int tmp[MAP_MAX * MAP_MAX];
    int n = 0, cur = goal;
    while (cur != start && n < MAP_MAX * MAP_MAX) { tmp[n++] = cur; cur = prev[cur]; }
    int len = n < maxlen ? n : maxlen;
    for (int i = 0; i < len; i++) {
        int c = tmp[n - 1 - i];
        path[i][0] = c % w->w; path[i][1] = c / w->w;
    }
    return len;
}

int world_random_open(int *cx, int *cz) {
    for (int t = 0; t < 200; t++) {
        int x = 1 + rand() % (g_world.w - 2), z = 1 + rand() % (g_world.h - 2);
        if (!world_solid_cell(x, z)) { *cx = x; *cz = z; return 1; }
    }
    *cx = 1; *cz = 1;
    return 0;
}
