#ifndef RENDER_H
#define RENDER_H
#include "common.h"

extern uint32_t g_fb[SCR_W * SCR_H];

typedef struct { V3 a[3]; } Basis;   /* columns: right, up, forward (scaled by half extents when used for boxes) */

void r_init(void);
/* 3D */
void r_begin3d(V3 cam, float yaw, float pitch, float fov_deg);
void r_set_fog(uint32_t col, float start, float end);
void r_sky(uint32_t top, uint32_t horizon, uint32_t ground);
/* axis-aligned box from min/max; faces mask bit0..5 = -x,+x,-y,+y,-z,+z */
void r_aabb(V3 mn, V3 mx, uint32_t col, int faces);
/* oriented box: center, three half-axis vectors */
void r_obox(V3 c, V3 ax, V3 ay, V3 az, uint32_t col);
/* convex polygon (world space), optional normal for culling/shading (pass zero normal for two-sided) */
void r_poly(const V3 *p, int n, uint32_t col, V3 normal);
/* camera-space (viewmodel) mode: geometry given in view space, always drawn over world */
void r_viewmodel_mode(int on);
void r_flush(void);
/* project world point; returns 0 if behind camera */
int r_project(V3 p, float *sx, float *sy, float *depth);
/* depth-tested screen-space square at world point (particles) */
void r_particle(V3 p, float size, uint32_t col);
void r_line3d(V3 a, V3 b, uint32_t col);

/* 2D */
void r_rect(int x, int y, int w, int h, uint32_t col);
void r_rect_a(int x, int y, int w, int h, uint32_t col, int alpha);   /* alpha 0..255 */
void r_rect_outline(int x, int y, int w, int h, uint32_t col);
void r_line(int x0, int y0, int x1, int y1, uint32_t col);
void r_line_a(int x0, int y0, int x1, int y1, uint32_t col, int alpha);
void r_circle(int cx, int cy, int rad, uint32_t col);
void r_disc_a(int cx, int cy, int rad, uint32_t col, int alpha);
void r_vignette(uint32_t col, float strength);   /* 0..1 */
void r_darken(int alpha);
int r_text(int x, int y, const char *s, uint32_t col, int scale);
int r_text_shadow(int x, int y, const char *s, uint32_t col, int scale);
int r_text_w(const char *s, int scale);
void r_text_center(int cx, int y, const char *s, uint32_t col, int scale);
void r_text_right(int rx, int y, const char *s, uint32_t col, int scale);

extern int g_tri_count;
#endif
