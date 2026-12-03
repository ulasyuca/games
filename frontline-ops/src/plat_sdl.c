/* PC platform layer (SDL2) for testing, plus a headless scripted mode:
 *   FL_SCRIPT=script.txt ./frontline_pc
 * script lines:  H <from> <to> <BTN+BTN|-> <lx> <ly> <rx> <ry>   hold input over frames
 *                S <frame> <file.ppm>                              screenshot
 *                Q <frame>                                         quit
 */
#include "common.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <time.h>

static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static SDL_GameController *pad;
static int quit_flag;
static uint32_t prev_buttons;
static int prev_mouse_down;
static int headless;
static long frame;
static double busy_acc, busy_max;
static double t_poll;

typedef struct { char kind; long a, b; uint32_t btn; float lx, ly, rx, ry; char file[128]; } Cmd;
static Cmd cmds[512];
static int ncmds;

static double wall(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

static uint32_t parse_btn(const char *s) {
    static const struct { const char *n; uint32_t b; } map[] = {
        {"UP", BTN_UP}, {"DOWN", BTN_DOWN}, {"LEFT", BTN_LEFT}, {"RIGHT", BTN_RIGHT}, {"X", BTN_CROSS},
        {"O", BTN_CIRCLE}, {"SQ", BTN_SQUARE}, {"TRI", BTN_TRIANGLE}, {"L", BTN_L}, {"R", BTN_R},
        {"START", BTN_START}, {"SELECT", BTN_SELECT}, {"BACK", 1u << 20}};
    uint32_t b = 0;
    char tmp[128];
    strncpy(tmp, s, 127);
    tmp[127] = 0;
    for (char *tok = strtok(tmp, "+"); tok; tok = strtok(NULL, "+"))
        for (unsigned i = 0; i < sizeof(map) / sizeof(map[0]); i++)
            if (!strcmp(tok, map[i].n)) b |= map[i].b;
    return b;
}

static void load_script(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "no script %s\n", path); exit(1); }
    char line[256];
    while (fgets(line, sizeof(line), f) && ncmds < 512) {
        Cmd *c = &cmds[ncmds];
        memset(c, 0, sizeof(*c));
        char b[64];
        if (line[0] == 'H' && sscanf(line + 1, "%ld %ld %63s %f %f %f %f", &c->a, &c->b, b, &c->lx, &c->ly, &c->rx, &c->ry) >= 3) {
            c->kind = 'H'; c->btn = parse_btn(b); ncmds++;
        } else if (line[0] == 'S' && sscanf(line + 1, "%ld %127s", &c->a, c->file) == 2) {
            c->kind = 'S'; ncmds++;
        } else if (line[0] == 'Q' && sscanf(line + 1, "%ld", &c->a) == 1) {
            c->kind = 'Q'; ncmds++;
        }
    }
    fclose(f);
}

static void sdl_audio_cb(void *ud, Uint8 *stream, int len) {
    (void)ud;
    audio_mix((int16_t *)stream, len / 4);
}

int plat_init(void) {
    const char *script = getenv("FL_SCRIPT");
    audio_init();
    srand(1234);
    if (script) {
        headless = 1;
        load_script(script);
        return 1;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) < 0) return 0;
    win = SDL_CreateWindow("Frontline Ops (PC test build)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCR_W * 2, SCR_H * 2, SDL_WINDOW_RESIZABLE);
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_PRESENTVSYNC);
    SDL_RenderSetLogicalSize(ren, SCR_W, SCR_H);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, SCR_W, SCR_H);
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) { pad = SDL_GameControllerOpen(i); break; }
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof(want));
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512; want.callback = sdl_audio_cb;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (dev) SDL_PauseAudioDevice(dev, 0);
    SDL_SetRelativeMouseMode(SDL_TRUE);
    return 1;
}

static void poll_headless(Input *in) {
    uint32_t b = 0;
    float lx = 0, ly = 0, rx = 0, ry = 0;
    for (int i = 0; i < ncmds; i++) {
        Cmd *c = &cmds[i];
        if (c->kind == 'H' && frame >= c->a && frame <= c->b) { b |= c->btn; lx += c->lx; ly += c->ly; rx += c->rx; ry += c->ry; }
        if (c->kind == 'Q' && frame >= c->a) quit_flag = 1;
    }
    memset(in, 0, sizeof(*in));
    in->back_touch = (b >> 20) & 1;
    b &= 0xFFFFF;
    in->buttons = b;
    in->pressed = b & ~prev_buttons;
    prev_buttons = b;
    in->lx = lx; in->ly = ly; in->rx = rx; in->ry = ry;
}

void plat_poll(Input *in) {
    t_poll = wall();
    if (headless) { poll_headless(in); return; }
    float mdx = 0, mdy = 0;
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) {
        if (ev.type == SDL_QUIT) quit_flag = 1;
        if (ev.type == SDL_MOUSEMOTION) { mdx += ev.motion.xrel; mdy += ev.motion.yrel; }
    }
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    uint32_t b = 0;
    if (k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_LSHIFT]) b |= BTN_UP;
    if (k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_X]) b |= BTN_DOWN;
    if (k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_G]) b |= BTN_LEFT;
    if (k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_F]) b |= BTN_RIGHT;
    if (k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_RETURN]) b |= BTN_CROSS;
    if (k[SDL_SCANCODE_C] || k[SDL_SCANCODE_BACKSPACE]) b |= BTN_CIRCLE;
    if (k[SDL_SCANCODE_R]) b |= BTN_SQUARE;
    if (k[SDL_SCANCODE_Q]) b |= BTN_TRIANGLE;
    if (k[SDL_SCANCODE_ESCAPE]) b |= BTN_START;
    if (k[SDL_SCANCODE_TAB]) b |= BTN_SELECT;
    Uint32 ms = SDL_GetRelativeMouseState(NULL, NULL);
    if (ms & SDL_BUTTON(SDL_BUTTON_LEFT)) b |= BTN_R;
    if (ms & SDL_BUTTON(SDL_BUTTON_RIGHT)) b |= BTN_L;
    float lx = 0, ly = 0;
    if (k[SDL_SCANCODE_A]) lx -= 1;
    if (k[SDL_SCANCODE_D]) lx += 1;
    if (k[SDL_SCANCODE_W]) ly -= 1;
    if (k[SDL_SCANCODE_S]) ly += 1;
    float rx = clampf(mdx * 0.08f, -1, 1), ry = clampf(mdy * 0.08f, -1, 1);
    if (pad) {
        float a;
        a = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX) / 32767.0f; if (fabsf(a) > fabsf(lx)) lx = a;
        a = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY) / 32767.0f; if (fabsf(a) > fabsf(ly)) ly = a;
        a = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX) / 32767.0f; if (fabsf(a) > fabsf(rx)) rx = a;
        a = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY) / 32767.0f; if (fabsf(a) > fabsf(ry)) ry = a;
        if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000) b |= BTN_R;
        if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 12000) b |= BTN_L;
        static const struct { int sb; uint32_t b; } pm[] = {
            {SDL_CONTROLLER_BUTTON_A, BTN_CROSS}, {SDL_CONTROLLER_BUTTON_B, BTN_CIRCLE}, {SDL_CONTROLLER_BUTTON_X, BTN_SQUARE},
            {SDL_CONTROLLER_BUTTON_Y, BTN_TRIANGLE}, {SDL_CONTROLLER_BUTTON_DPAD_UP, BTN_UP}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, BTN_DOWN},
            {SDL_CONTROLLER_BUTTON_DPAD_LEFT, BTN_LEFT}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, BTN_RIGHT}, {SDL_CONTROLLER_BUTTON_START, BTN_START},
            {SDL_CONTROLLER_BUTTON_BACK, BTN_SELECT}, {SDL_CONTROLLER_BUTTON_LEFTSTICK, BTN_UP}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, BTN_RIGHT},
            {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, BTN_LEFT}};
        for (unsigned i = 0; i < sizeof(pm) / sizeof(pm[0]); i++)
            if (SDL_GameControllerGetButton(pad, pm[i].sb)) b |= pm[i].b;
    }
    memset(in, 0, sizeof(*in));
    in->buttons = b;
    in->pressed = b & ~prev_buttons;
    prev_buttons = b;
    in->lx = lx; in->ly = ly; in->rx = rx; in->ry = ry;
    (void)prev_mouse_down;
}

static void save_ppm(const char *path, const uint32_t *px) {
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", SCR_W, SCR_H);
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        unsigned char c[3] = {(unsigned char)COL_R(px[i]), (unsigned char)COL_G(px[i]), (unsigned char)COL_B(px[i])};
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

void plat_present(const uint32_t *px) {
    double busy = wall() - t_poll;
    busy_acc += busy;
    if (busy > busy_max) busy_max = busy;
    if (headless) {
        for (int i = 0; i < ncmds; i++)
            if (cmds[i].kind == 'S' && cmds[i].a == frame) save_ppm(cmds[i].file, px);
        frame++;
        return;
    }
    SDL_UpdateTexture(tex, NULL, px, SCR_W * 4);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
    frame++;
}

double plat_time(void) { return headless ? frame / 30.0 : SDL_GetTicks() / 1000.0; }
int plat_should_quit(void) { return quit_flag; }
const char *plat_save_path(void) { return "frontline_settings.bin"; }
int plat_num_workers(void) { return 3; }
void plat_parallel(void (*fn)(int, int), int n) { for (int i = 0; i < n; i++) fn(i, n); }

void plat_shutdown(void) {
    if (frame) fprintf(stderr, "frames=%ld avg_cpu_ms=%.3f max_ms=%.3f\n", frame, busy_acc * 1000 / frame, busy_max * 1000);
    if (!headless) SDL_Quit();
}
