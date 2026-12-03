/* Software 3D renderer: z-buffered, gouraud-shaded, fogged triangles.
 * Triangles are queued, then rasterized in horizontal bands (in parallel
 * on Vita's spare cores). Internal resolution 480x272. */
#include "render.h"

uint32_t g_fb[SCR_W * SCR_H];
static float g_zb[SCR_W * SCR_H];
static uint8_t g_vig[SCR_W * SCR_H];
int g_tri_count;

typedef struct { float x, y, z, r, g, b; } SV;
typedef struct { SV v[3]; } Tri;
#define MAX_TRIS 14000
static Tri tris[MAX_TRIS];
static int ntris;

/* camera */
static V3 cam_p, cam_r, cam_u, cam_f;
static float proj_f = 240.0f, half_w = SCR_W / 2.0f, half_h = SCR_H / 2.0f;
static float tan_x, tan_y;
static float fog_s = 20, fog_e = 60, fog_r = 180, fog_g = 190, fog_b = 200;
static int vm_mode;
static uint32_t sky_top, sky_hor, sky_gnd;
static float horizon_y;
static const float NEAR_Z = 0.06f;
static V3 light_dir;

void r_init(void) {
    light_dir = vnorm(v3(0.45f, 0.8f, 0.3f));
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++) {
            float dx = (x - half_w) / half_w, dy = (y - half_h) / half_h;
            float d = sqrtf(dx * dx * 0.8f + dy * dy * 1.1f);
            float v = clampf((d - 0.45f) / 0.75f, 0, 1);
            g_vig[y * SCR_W + x] = (uint8_t)(v * v * 255);
        }
}

void r_begin3d(V3 cam, float yaw, float pitch, float fov_deg) {
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    cam_p = cam;
    cam_f = v3(sy * cp, sp, cy * cp);
    cam_r = v3(cy, 0, -sy);
    cam_u = v3(-sy * sp, cp, -cy * sp);
    float t = tanf(fov_deg * 0.5f * (float)M_PI / 180.0f);
    proj_f = half_w / t;
    tan_x = t;
    tan_y = half_h / proj_f;
    horizon_y = half_h - tanf(pitch) * proj_f;
    ntris = 0;
    vm_mode = 0;
}

void r_set_fog(uint32_t col, float start, float end) {
    fog_r = COL_R(col); fog_g = COL_G(col); fog_b = COL_B(col);
    fog_s = start; fog_e = end;
}

void r_sky(uint32_t top, uint32_t horizon, uint32_t ground) {
    sky_top = top; sky_hor = horizon; sky_gnd = ground;
}

void r_viewmodel_mode(int on) { vm_mode = on; }

static inline V3 to_view(V3 p) {
    V3 d = vsub(p, cam_p);
    return v3(vdot(d, cam_r), vdot(d, cam_u), vdot(d, cam_f));
}

/* sphere frustum test in view space */
static int sphere_visible(V3 c, float rad) {
    if (vm_mode) return 1;
    V3 v = to_view(c);
    if (v.z < -rad) return 0;
    if (v.z - rad > fog_e) return 0;
    float zz = v.z + rad * 1.6f;
    if (fabsf(v.x) - rad * 1.2f > zz * tan_x) return 0;
    if (fabsf(v.y) - rad * 1.2f > zz * tan_y) return 0;
    return 1;
}

static void emit_poly(V3 *vp, int n, float cr, float cg, float cb) {
    /* vp in view space; clip against near plane */
    V3 clip[12];
    int m = 0;
    for (int i = 0; i < n; i++) {
        V3 a = vp[i], b = vp[(i + 1) % n];
        int ain = a.z >= NEAR_Z, bin = b.z >= NEAR_Z;
        if (ain) clip[m++] = a;
        if (ain != bin) {
            float t = (NEAR_Z - a.z) / (b.z - a.z);
            clip[m++] = v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, NEAR_Z);
        }
        if (m >= 11) break;
    }
    if (m < 3) return;
    SV sv[12];
    int allfar = 1;
    for (int i = 0; i < m; i++) {
        float z = clip[i].z, iz = 1.0f / z;
        float f = vm_mode ? 0.0f : clampf((z - fog_s) / (fog_e - fog_s), 0, 1);
        if (f < 1.0f) allfar = 0;
        sv[i].x = half_w + clip[i].x * proj_f * iz;
        sv[i].y = half_h - clip[i].y * proj_f * iz;
        sv[i].z = vm_mode ? iz + 100.0f : iz;
        sv[i].r = cr + (fog_r - cr) * f;
        sv[i].g = cg + (fog_g - cg) * f;
        sv[i].b = cb + (fog_b - cb) * f;
    }
    if (allfar && !vm_mode) return;   /* fully fogged: sky covers it */
    for (int i = 1; i + 1 < m; i++) {
        if (ntris >= MAX_TRIS) return;
        Tri *t = &tris[ntris++];
        t->v[0] = sv[0]; t->v[1] = sv[i]; t->v[2] = sv[i + 1];
    }
}

void r_poly(const V3 *p, int n, uint32_t col, V3 normal) {
    float shade = 1.0f;
    int has_n = (normal.x != 0 || normal.y != 0 || normal.z != 0);
    if (has_n) {
        V3 eye = vm_mode ? v3(0, 0, 0) : cam_p;
        if (vdot(normal, vsub(p[0], eye)) >= 0) return;   /* back face */
        V3 L = light_dir;
        if (vm_mode) L = v3(vdot(light_dir, cam_r), vdot(light_dir, cam_u), vdot(light_dir, cam_f));
        float d = vdot(normal, L);
        shade = 0.58f + 0.42f * (d > 0 ? d : d * 0.25f);
    }
    V3 vp[12];
    if (n > 10) n = 10;
    for (int i = 0; i < n; i++) vp[i] = vm_mode ? p[i] : to_view(p[i]);
    emit_poly(vp, n, COL_R(col) * shade, COL_G(col) * shade, COL_B(col) * shade);
}

static void box_faces(V3 c[8], uint32_t col, int faces, const V3 *nrm) {
    /* corner index bits: x=1, y=2, z=4 */
    static const int F[6][4] = {
        {0, 4, 6, 2}, {1, 3, 7, 5},   /* -x, +x */
        {0, 1, 5, 4}, {2, 6, 7, 3},   /* -y, +y */
        {0, 2, 3, 1}, {4, 5, 7, 6}    /* -z, +z */
    };
    for (int f = 0; f < 6; f++) {
        if (!(faces & (1 << f))) continue;
        V3 q[4] = {c[F[f][0]], c[F[f][1]], c[F[f][2]], c[F[f][3]]};
        r_poly(q, 4, col, nrm[f]);
    }
}

void r_aabb(V3 mn, V3 mx, uint32_t col, int faces) {
    V3 ctr = vmul(vadd(mn, mx), 0.5f);
    float rad = vlen(vsub(mx, ctr));
    if (!sphere_visible(ctr, rad)) return;
    V3 c[8];
    for (int i = 0; i < 8; i++)
        c[i] = v3(i & 1 ? mx.x : mn.x, i & 2 ? mx.y : mn.y, i & 4 ? mx.z : mn.z);
    static const V3 N[6] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
    box_faces(c, col, faces, N);
}

void r_obox(V3 ctr, V3 ax, V3 ay, V3 az, uint32_t col) {
    float rad = vlen(ax) + vlen(ay) + vlen(az);
    if (!sphere_visible(ctr, rad)) return;
    V3 c[8];
    for (int i = 0; i < 8; i++) {
        V3 p = ctr;
        p = vadd(p, vmul(ax, i & 1 ? 1.f : -1.f));
        p = vadd(p, vmul(ay, i & 2 ? 1.f : -1.f));
        p = vadd(p, vmul(az, i & 4 ? 1.f : -1.f));
        c[i] = p;
    }
    V3 nx = vnorm(ax), ny = vnorm(ay), nz = vnorm(az);
    V3 N[6] = {vmul(nx, -1), nx, vmul(ny, -1), ny, vmul(nz, -1), nz};
    box_faces(c, col, 0x3F, N);
}

/* ---------------- rasterizer ---------------- */
static void raster_tri(const Tri *t, int y0, int y1) {
    const SV *a = &t->v[0], *b = &t->v[1], *c = &t->v[2], *tmp;
    if (b->y < a->y) { tmp = a; a = b; b = tmp; }
    if (c->y < a->y) { tmp = a; a = c; c = tmp; }
    if (c->y < b->y) { tmp = b; b = c; c = tmp; }
    int ys = (int)ceilf(a->y - 0.5f), ye = (int)ceilf(c->y - 0.5f);
    if (ys < y0) ys = y0;
    if (ye > y1) ye = y1;
    if (ys >= ye) return;
    float e1x = b->x - a->x, e1y = b->y - a->y, e2x = c->x - a->x, e2y = c->y - a->y;
    float area = e1x * e2y - e2x * e1y;
    if (fabsf(area) < 1e-4f) return;
    float ia = 1.0f / area;
#define GRAD(F, dx, dy) float d1##F = b->F - a->F, d2##F = c->F - a->F; \
    float dx = (d1##F * e2y - d2##F * e1y) * ia, dy = (d2##F * e1x - d1##F * e2x) * ia;
    GRAD(z, dzdx, dzdy)
    GRAD(r, drdx, drdy)
    GRAD(g, dgdx, dgdy)
    GRAD(b, dbdx, dbdy)
#undef GRAD
    int flat = fabsf(drdx) + fabsf(dgdx) + fabsf(dbdx) + fabsf(drdy) + fabsf(dgdy) + fabsf(dbdy) < 0.02f;
    uint32_t flatcol = RGB(clampi((int)a->r, 0, 255), clampi((int)a->g, 0, 255), clampi((int)a->b, 0, 255));
    float invac = 1.0f / (c->y - a->y);
    for (int y = ys; y < ye; y++) {
        float py = y + 0.5f;
        float xl = a->x + (py - a->y) * (c->x - a->x) * invac;
        float xr;
        if (py < b->y) xr = a->x + (py - a->y) * (b->x - a->x) / (b->y - a->y);
        else xr = b->x + (py - b->y) * (c->x - b->x) / (c->y - b->y);
        if (xl > xr) { float s = xl; xl = xr; xr = s; }
        int xs = (int)ceilf(xl - 0.5f), xe = (int)ceilf(xr - 0.5f);
        if (xs < 0) xs = 0;
        if (xe > SCR_W) xe = SCR_W;
        int n = xe - xs;
        if (n <= 0) continue;
        float px = xs + 0.5f - a->x, pyy = py - a->y;
        float z = a->z + dzdx * px + dzdy * pyy;
        float *zp = g_zb + y * SCR_W + xs;
        uint32_t *cp = g_fb + y * SCR_W + xs;
        if (flat) {
            for (int i = 0; i < n; i++) {
                if (z > zp[i]) { zp[i] = z; cp[i] = flatcol; }
                z += dzdx;
            }
        } else {
            float r0 = a->r + drdx * px + drdy * pyy, g0 = a->g + dgdx * px + dgdy * pyy, b0 = a->b + dbdx * px + dbdy * pyy;
            float r1 = r0 + drdx * (n - 1), g1 = g0 + dgdx * (n - 1), b1 = b0 + dbdx * (n - 1);
            r0 = clampf(r0, 0, 255.5f); r1 = clampf(r1, 0, 255.5f);
            g0 = clampf(g0, 0, 255.5f); g1 = clampf(g1, 0, 255.5f);
            b0 = clampf(b0, 0, 255.5f); b1 = clampf(b1, 0, 255.5f);
            float inv = n > 1 ? 1.0f / (n - 1) : 0;
            int32_t ri = (int32_t)(r0 * 65536), gi = (int32_t)(g0 * 65536), bi = (int32_t)(b0 * 65536);
            int32_t dr = (int32_t)((r1 - r0) * inv * 65536), dg = (int32_t)((g1 - g0) * inv * 65536), db = (int32_t)((b1 - b0) * inv * 65536);
            for (int i = 0; i < n; i++) {
                if (z > zp[i]) {
                    zp[i] = z;
                    cp[i] = 0xFF000000u | ((uint32_t)bi & 0xFF0000u) | (((uint32_t)gi >> 8) & 0xFF00u) | ((uint32_t)ri >> 16);
                }
                z += dzdx; ri += dr; gi += dg; bi += db;
            }
        }
    }
}

static void lerp_col(uint32_t a, uint32_t b, float t, uint32_t *out) {
    *out = RGB((int)lerpf(COL_R(a), COL_R(b), t), (int)lerpf(COL_G(a), COL_G(b), t), (int)lerpf(COL_B(a), COL_B(b), t));
}

static void band_fn(int idx, int n) {
    int y0 = SCR_H * idx / n, y1 = SCR_H * (idx + 1) / n;
    /* background: sky gradient above horizon, ground color below */
    for (int y = y0; y < y1; y++) {
        uint32_t col;
        float hy = horizon_y;
        if (y < hy) {
            float t = clampf((hy - y) / (SCR_H * 0.9f), 0, 1);
            lerp_col(sky_hor, sky_top, t, &col);
        } else {
            float t = clampf((y - hy) / 25.0f, 0, 1);
            lerp_col(sky_hor, sky_gnd, t, &col);
        }
        uint32_t *row = g_fb + y * SCR_W;
        float *zr = g_zb + y * SCR_W;
        for (int x = 0; x < SCR_W; x++) { row[x] = col; zr[x] = 0.0f; }
    }
    for (int i = 0; i < ntris; i++) raster_tri(&tris[i], y0, y1);
}

void r_flush(void) {
    g_tri_count = ntris;
    int nb = plat_num_workers();
    if (nb < 1) nb = 1;
    plat_parallel(band_fn, nb);
    ntris = 0;
}

int r_project(V3 p, float *sx, float *sy, float *depth) {
    V3 v = to_view(p);
    if (v.z < NEAR_Z) return 0;
    *sx = half_w + v.x * proj_f / v.z;
    *sy = half_h - v.y * proj_f / v.z;
    if (depth) *depth = v.z;
    return 1;
}

void r_particle(V3 p, float size, uint32_t col) {
    float sx, sy, z;
    if (!r_project(p, &sx, &sy, &z)) return;
    float iz = 1.0f / z;
    int s = (int)(size * proj_f * iz);
    if (s < 1) s = 1;
    if (s > 12) s = 12;
    int x0 = (int)sx - s / 2, y0 = (int)sy - s / 2;
    for (int y = y0; y < y0 + s; y++) {
        if (y < 0 || y >= SCR_H) continue;
        for (int x = x0; x < x0 + s; x++) {
            if (x < 0 || x >= SCR_W) continue;
            int i = y * SCR_W + x;
            if (iz > g_zb[i]) g_fb[i] = col;
        }
    }
}

void r_line3d(V3 a, V3 b, uint32_t col) {
    V3 va = to_view(a), vb = to_view(b);
    if (va.z < NEAR_Z && vb.z < NEAR_Z) return;
    if (va.z < NEAR_Z) { float t = (NEAR_Z - va.z) / (vb.z - va.z); va = vadd(va, vmul(vsub(vb, va), t)); }
    if (vb.z < NEAR_Z) { float t = (NEAR_Z - vb.z) / (va.z - vb.z); vb = vadd(vb, vmul(vsub(va, vb), t)); }
    int x0 = (int)(half_w + va.x * proj_f / va.z), y0 = (int)(half_h - va.y * proj_f / va.z);
    int x1 = (int)(half_w + vb.x * proj_f / vb.z), y1 = (int)(half_h - vb.y * proj_f / vb.z);
    r_line_a(x0, y0, x1, y1, col, 170);
}

/* ---------------- 2D ---------------- */
void r_rect(int x, int y, int w, int h, uint32_t col) {
    int x0 = clampi(x, 0, SCR_W), x1 = clampi(x + w, 0, SCR_W);
    int y0 = clampi(y, 0, SCR_H), y1 = clampi(y + h, 0, SCR_H);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *row = g_fb + yy * SCR_W;
        for (int xx = x0; xx < x1; xx++) row[xx] = col;
    }
}

static inline uint32_t blend(uint32_t d, uint32_t s, int a) {
    int ia = 256 - a;
    a += 1;
    int r = (COL_R(s) * a + COL_R(d) * ia) >> 8;
    int g = (COL_G(s) * a + COL_G(d) * ia) >> 8;
    int b = (COL_B(s) * a + COL_B(d) * ia) >> 8;
    return RGB(clampi(r, 0, 255), clampi(g, 0, 255), clampi(b, 0, 255));
}

void r_rect_a(int x, int y, int w, int h, uint32_t col, int alpha) {
    if (alpha <= 0) return;
    if (alpha >= 255) { r_rect(x, y, w, h, col); return; }
    int x0 = clampi(x, 0, SCR_W), x1 = clampi(x + w, 0, SCR_W);
    int y0 = clampi(y, 0, SCR_H), y1 = clampi(y + h, 0, SCR_H);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *row = g_fb + yy * SCR_W;
        for (int xx = x0; xx < x1; xx++) row[xx] = blend(row[xx], col, alpha);
    }
}

void r_rect_outline(int x, int y, int w, int h, uint32_t col) {
    r_rect(x, y, w, 1, col); r_rect(x, y + h - 1, w, 1, col);
    r_rect(x, y, 1, h, col); r_rect(x + w - 1, y, 1, h, col);
}

void r_line_a(int x0, int y0, int x1, int y1, uint32_t col, int alpha) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, guard = 0;
    for (;;) {
        if (x0 >= 0 && x0 < SCR_W && y0 >= 0 && y0 < SCR_H) {
            uint32_t *p = &g_fb[y0 * SCR_W + x0];
            *p = alpha >= 255 ? col : blend(*p, col, alpha);
        }
        if ((x0 == x1 && y0 == y1) || ++guard > 2000) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void r_line(int x0, int y0, int x1, int y1, uint32_t col) { r_line_a(x0, y0, x1, y1, col, 255); }

void r_circle(int cx, int cy, int rad, uint32_t col) {
    int seg = 24;
    for (int i = 0; i < seg; i++) {
        float a0 = i * 2 * M_PI / seg, a1 = (i + 1) * 2 * M_PI / seg;
        r_line(cx + (int)(cosf(a0) * rad), cy + (int)(sinf(a0) * rad), cx + (int)(cosf(a1) * rad), cy + (int)(sinf(a1) * rad), col);
    }
}

void r_disc_a(int cx, int cy, int rad, uint32_t col, int alpha) {
    for (int y = -rad; y <= rad; y++) {
        int w = (int)sqrtf((float)(rad * rad - y * y));
        int yy = cy + y;
        if (yy < 0 || yy >= SCR_H) continue;
        for (int x = cx - w; x <= cx + w; x++) {
            if (x < 0 || x >= SCR_W) continue;
            uint32_t *p = &g_fb[yy * SCR_W + x];
            *p = blend(*p, col, alpha);
        }
    }
}

void r_vignette(uint32_t col, float strength) {
    int s = (int)(clampf(strength, 0, 1) * 256);
    if (s <= 0) return;
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        int a = (g_vig[i] * s) >> 8;
        if (a > 4) g_fb[i] = blend(g_fb[i], col, a);
    }
}

void r_darken(int alpha) {
    int k = 256 - alpha;
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        uint32_t c = g_fb[i];
        g_fb[i] = RGB((COL_R(c) * k) >> 8, (COL_G(c) * k) >> 8, (COL_B(c) * k) >> 8);
    }
}

/* 5x7 font, ASCII 32..95 */
static const uint8_t font5x7[64][7] = {
    {0, 0, 0, 0, 0, 0, 0}, {4, 4, 4, 4, 4, 0, 4}, {10, 10, 0, 0, 0, 0, 0}, {10, 31, 10, 10, 31, 10, 0},
    {4, 15, 20, 14, 5, 30, 4}, {24, 25, 2, 4, 8, 19, 3}, {12, 18, 20, 8, 21, 18, 13}, {4, 4, 0, 0, 0, 0, 0},
    {2, 4, 8, 8, 8, 4, 2}, {8, 4, 2, 2, 2, 4, 8}, {0, 4, 21, 14, 21, 4, 0}, {0, 4, 4, 31, 4, 4, 0},
    {0, 0, 0, 0, 0, 4, 8}, {0, 0, 0, 31, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 4}, {1, 1, 2, 4, 8, 16, 16},
    {14, 17, 17, 17, 17, 17, 14}, {4, 12, 4, 4, 4, 4, 14}, {14, 17, 1, 2, 4, 8, 31}, {31, 2, 4, 2, 1, 17, 14},
    {2, 6, 10, 18, 31, 2, 2}, {31, 16, 30, 1, 1, 17, 14}, {6, 8, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8},
    {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 2, 12}, {0, 4, 0, 0, 0, 4, 0}, {0, 4, 0, 0, 0, 4, 8},
    {2, 4, 8, 16, 8, 4, 2}, {0, 0, 31, 0, 31, 0, 0}, {8, 4, 2, 1, 2, 4, 8}, {14, 17, 1, 2, 4, 0, 4},
    {14, 17, 23, 21, 23, 16, 14}, {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14},
    {28, 18, 17, 17, 17, 18, 28}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16}, {14, 17, 16, 23, 17, 17, 15},
    {17, 17, 17, 31, 17, 17, 17}, {14, 4, 4, 4, 4, 4, 14}, {7, 2, 2, 2, 2, 18, 12}, {17, 18, 20, 24, 20, 18, 17},
    {16, 16, 16, 16, 16, 16, 31}, {17, 27, 21, 21, 17, 17, 17}, {17, 17, 25, 21, 19, 17, 17}, {14, 17, 17, 17, 17, 17, 14},
    {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17}, {15, 16, 16, 14, 1, 1, 30},
    {31, 4, 4, 4, 4, 4, 4}, {17, 17, 17, 17, 17, 17, 14}, {17, 17, 17, 17, 17, 10, 4}, {17, 17, 17, 21, 21, 21, 10},
    {17, 17, 10, 4, 10, 17, 17}, {17, 17, 17, 10, 4, 4, 4}, {31, 1, 2, 4, 8, 16, 31}, {14, 8, 8, 8, 8, 8, 14},
    {16, 16, 8, 4, 2, 1, 1}, {14, 2, 2, 2, 2, 2, 14}, {4, 10, 17, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0, 31},
};

int r_text(int x, int y, const char *s, uint32_t col, int scale) {
    int x0 = x;
    for (; *s; s++) {
        int ch = (unsigned char)*s;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 95) ch = '?';
        const uint8_t *g = font5x7[ch - 32];
        for (int row = 0; row < 7; row++)
            for (int c = 0; c < 5; c++)
                if (g[row] & (16 >> c)) {
                    if (scale == 1) {
                        int px = x + c, py = y + row;
                        if (px >= 0 && px < SCR_W && py >= 0 && py < SCR_H) g_fb[py * SCR_W + px] = col;
                    } else r_rect(x + c * scale, y + row * scale, scale, scale, col);
                }
        x += 6 * scale;
    }
    return x - x0;
}

int r_text_shadow(int x, int y, const char *s, uint32_t col, int scale) {
    r_text(x + 1, y + 1, s, RGB(0, 0, 0), scale);
    return r_text(x, y, s, col, scale);
}

int r_text_w(const char *s, int scale) { return (int)strlen(s) * 6 * scale - scale; }

void r_text_center(int cx, int y, const char *s, uint32_t col, int scale) {
    r_text_shadow(cx - r_text_w(s, scale) / 2, y, s, col, scale);
}

void r_text_right(int rx, int y, const char *s, uint32_t col, int scale) {
    r_text_shadow(rx - r_text_w(s, scale), y, s, col, scale);
}
