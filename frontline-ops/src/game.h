#ifndef GAME_H
#define GAME_H
#include "common.h"
#include "world.h"

/* ---------------- weapons ---------------- */
enum { WT_MELEE, WT_PISTOL, WT_SMG, WT_AR, WT_SHOTGUN, WT_LMG, WT_SNIPER, WT_DMR };
enum {
    W_KNIFE, W_P9, W_MAG, W_VEX, W_RK7, W_BRAKE, W_HAMMER, W_MARKSMAN, W_LONGBOW, W_COUNT
};
typedef struct {
    const char *name;
    int type;
    float dmg, dmg_min, range_full, range_min;
    int pellets;
    float rpm;
    int automatic;
    int mag, reserve;
    float reload;
    float hip_spread, ads_spread;   /* radians */
    float recoil;                   /* pitch kick, radians */
    float ads_fov;
    float move_mult;
    float ads_time;
    float head_mult;
    int sound;
} WeaponDef;
extern const WeaponDef g_weapons[W_COUNT];

/* ---------------- sounds ---------------- */
enum {
    SND_PISTOL, SND_RIFLE, SND_SMG, SND_SHOTGUN, SND_SNIPER, SND_LMG, SND_KNIFE,
    SND_HIT, SND_HEADSHOT, SND_KILL, SND_RELOAD, SND_EMPTY, SND_EXPLODE, SND_BLIP,
    SND_SELECT, SND_HURT, SND_STREAK, SND_STEP, SND_THROW, SND_COUNT
};
void snd_play(int id, float vol, float pan);
void snd_play_at(int id, V3 pos, float vol);

/* ---------------- modes / settings ---------------- */
enum { MODE_FFA, MODE_TDM, MODE_GUNGAME, MODE_TRAINING, MODE_COUNT };
enum { DIFF_RECRUIT, DIFF_REGULAR, DIFF_HARDENED, DIFF_VETERAN, DIFF_COUNT };
enum { TRAIN_FREE, TRAIN_CHALLENGE };

typedef struct {
    int mode, map, bots, difficulty, score_limit_idx, time_limit_idx;
    int primary, secondary;
    int train_kind;
} MatchConfig;

typedef struct {
    float sens;          /* 0.5 .. 2.0 */
    float ads_sens;
    int invert_y;
    int aim_assist;
    int volume;          /* 0..10 */
    int show_fps;
    float best_challenge;  /* seconds, 0 = none */
} Settings;
extern Settings g_settings;
void settings_save(void);
void settings_load(void);

/* ---------------- entities ---------------- */
#define MAX_ENTS 12
#define PATH_MAX_LEN 96

typedef struct {
    int state;
    int target;
    float think_t, react_t, fire_hold_t, fire_pause_t;
    float strafe_t; int strafe_dir;
    int path[PATH_MAX_LEN][2]; int path_len, path_i;
    V3 last_seen; float last_seen_t;
    float aim_ex, aim_ey;          /* aim error offsets (radians) */
    float stuck_t; V3 stuck_pos;
    int wants_jump, crouch_pref;
    float look_yaw;
    int aim_head;
    float grenade_cd;
    float target_x;                /* training dummies: patrol */
    int dummy_home;
} Bot;

typedef struct {
    int active, is_bot, team;     /* team 0 = none (FFA), 1 = A, 2 = B */
    char name[16];
    uint32_t color;
    V3 pos, vel;
    float yaw, pitch;
    int on_ground, crouch, sprint;
    float crouch_amt;
    float health;
    float regen_t;
    int alive;
    float respawn_t, dead_t;
    int wpn[2], cur, mag[2], reserve[2];
    float fire_cd, reload_t, switch_t, ads, melee_t;
    float bloom, recoil_y, recoil_x;
    int trigger_held;
    int grenades;
    int kills, deaths, score, streak, gg_level, headshots, assists;
    float last_fired;
    float walk_phase;
    float hurt_t, hurt_yaw;
    int last_attacker;
    float dmg_from[MAX_ENTS];
    int dummy;                    /* training target (never shoots) */
    float spawn_prot;
    Bot bot;
} Ent;

typedef struct {
    int active, owner;
    V3 pos, vel;
    float fuse;
} Grenade;

typedef struct { V3 pos, vel; float life, size; uint32_t col; int gravity; } Particle;
typedef struct { V3 a, b; float life; } Tracer;
typedef struct { char text[48]; float t; uint32_t col; } FeedLine;
typedef struct { char text[24]; float t; } Popup;

typedef struct {
    MatchConfig cfg;
    Ent ents[MAX_ENTS];
    int nents;
    int player;                   /* index of human */
    Grenade gren[16];
    Particle parts[256];
    Tracer tracers[32];
    FeedLine feed[5];
    Popup popups[4];
    float time, time_limit;
    int score_limit;
    int team_score[3];
    int over; int winner; int winner_team; float over_t;
    float hitmarker_t; int hitmarker_kill;
    float shake;
    float uav_t;
    int streak_ready;             /* 0 none, 1 UAV, 2 airstrike */
    float airstrike_t; int airstrike_pending;
    V3 airstrike_pos[3];
    float muzzle_t;
    float msg_t; char msg[48];
    /* training */
    int train_kills, train_shots, train_hits, train_heads;
    float train_time; int train_started, train_done; float countdown;
    float total_damage;
    int paused, show_scores;
    float fps; float frame_ms;
} Game;

extern Game g_game;

void game_start(const MatchConfig *cfg);
void game_update(const Input *in, float dt);
void game_draw(void);
int game_mode_score_limit(int mode, int idx);
float game_time_limit(int idx);

/* internal, shared between game.c / bots.c / hud.c */
Ent *game_player(void);
int is_enemy(const Ent *a, const Ent *b);
V3 ent_eye(const Ent *e);
void ent_fire(Ent *e, int idx);
void ent_move(Ent *e, float fwd, float strafe, int jump, float dt);
void ent_reload(Ent *e);
void ent_switch(Ent *e);
void ent_melee(Ent *e, int idx);
void throw_grenade(Ent *e, int idx);
void bot_update(Ent *e, int idx, float dt);
void bot_reset(Ent *e);
void hud_draw(void);
void feed_add(const char *s, uint32_t col);
void popup_add(const char *s);
void spawn_particles(V3 p, int n, uint32_t col, float speed, float life, float size, int grav);
#endif
