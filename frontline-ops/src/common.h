/* Frontline Ops - a low-poly FPS for PS Vita (and PC for testing) */
#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

#define SCR_W 480
#define SCR_H 272

#ifndef M_PI
#define M_PI 3.14159265358979f
#endif

typedef struct { float x, y, z; } V3;

static inline V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static inline V3 vadd(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V3 vsub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 vmul(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float vdot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline float vlen(V3 a) { return sqrtf(vdot(a, a)); }
static inline V3 vnorm(V3 a) { float l = vlen(a); return l > 1e-6f ? vmul(a, 1.0f / l) : v3(0, 0, 0); }
static inline V3 vcross(V3 a, V3 b) { return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float frand(void) { return (float)(rand() & 0xFFFF) / 65535.0f; }
static inline float frand2(void) { return frand() * 2.0f - 1.0f; }
static inline float wrap_angle(float a) {
    while (a > M_PI) a -= 2 * M_PI;
    while (a < -M_PI) a += 2 * M_PI;
    return a;
}
/* forward vector from yaw/pitch (yaw 0 = +z, positive yaw turns toward +x) */
static inline V3 dir_from(float yaw, float pitch) {
    return v3(sinf(yaw) * cosf(pitch), sinf(pitch), cosf(yaw) * cosf(pitch));
}

/* colors are 0xAABBGGRR (matches Vita A8B8G8R8 and SDL ABGR8888) */
#define RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))
#define COL_R(c) ((c) & 0xFF)
#define COL_G(c) (((c) >> 8) & 0xFF)
#define COL_B(c) (((c) >> 16) & 0xFF)

/* ---------------- input ---------------- */
enum {
    BTN_UP = 1 << 0, BTN_DOWN = 1 << 1, BTN_LEFT = 1 << 2, BTN_RIGHT = 1 << 3,
    BTN_CROSS = 1 << 4, BTN_CIRCLE = 1 << 5, BTN_SQUARE = 1 << 6, BTN_TRIANGLE = 1 << 7,
    BTN_L = 1 << 8, BTN_R = 1 << 9, BTN_START = 1 << 10, BTN_SELECT = 1 << 11
};

typedef struct {
    float lx, ly, rx, ry;        /* -1..1, raw (deadzone applied by game) */
    uint32_t buttons;            /* held */
    uint32_t pressed;            /* went down this frame */
    int touch_n;                 /* front touch points, screen coords (480x272) */
    float touch_x[4], touch_y[4];
    int touch_tap;               /* a new front touch started this frame */
    float tap_x, tap_y;
    int back_touch;              /* rear touchpad held */
} Input;

/* ---------------- platform layer ---------------- */
int plat_init(void);
void plat_poll(Input *in);
void plat_present(const uint32_t *pixels);   /* SCR_W*SCR_H */
double plat_time(void);                      /* seconds */
int plat_should_quit(void);
void plat_shutdown(void);
const char *plat_save_path(void);
/* run fn(i, n) for i in 0..n-1, possibly in parallel; returns when all done */
void plat_parallel(void (*fn)(int idx, int n), int n);
int plat_num_workers(void);

/* audio.c - called by the platform audio thread */
void audio_init(void);
void audio_mix(int16_t *out, int frames);   /* stereo interleaved, 48 kHz */

#endif
