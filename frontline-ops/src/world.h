#ifndef WORLD_H
#define WORLD_H
#include "common.h"

#define MAP_MAX 48

enum { MAP_DOCKYARD, MAP_OUTPOST, MAP_FACTORY, MAP_RANGE, MAP_COUNT };

typedef struct {
    int w, h;
    float height[MAP_MAX][MAP_MAX];   /* 0 = open floor */
    uint32_t color[MAP_MAX][MAP_MAX];
    char cell[MAP_MAX][MAP_MAX];
    int nspawn[3];                    /* 0 = any/FFA, 1 = team A, 2 = team B */
    int spawn[3][64][2];
    int ntarget;                      /* training targets */
    int target[32][2];
    const char *name;
    uint32_t sky_top, sky_hor, ground1, ground2;
    float fog_s, fog_e;
} World;

extern World g_world;
extern const char *g_map_names[MAP_COUNT];

void world_load(int id);
void world_draw(V3 cam);
float world_height_at(float x, float z);               /* solid height of cell */
int world_solid_cell(int cx, int cz);
/* ray cast through the block grid; returns distance to hit (or maxd) and the hit normal */
float world_raycast(V3 o, V3 d, float maxd, V3 *normal);
int world_los(V3 a, V3 b);
/* move a cylinder (radius r, height h) with collision; returns new position, sets on_ground */
V3 world_move(V3 pos, V3 delta, float r, float h, int *on_ground, float *vy);
float world_ground_at(V3 pos, float r);
/* pathfinding on the grid: fills path (cells), returns length */
int world_path(int sx, int sz, int gx, int gz, int (*path)[2], int maxlen);
int world_random_open(int *cx, int *cz);
#endif
