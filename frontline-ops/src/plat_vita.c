/* PS Vita platform layer: display, controls, touch, audio, worker threads. */
#include "common.h"
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/cpu.h>
#include <psp2/display.h>
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include <psp2/audioout.h>
#include <psp2/power.h>
#include <psp2/io/stat.h>

#define FB_SIZE (2 * 1024 * 1024)   /* big enough for 960x544x4, 256KB aligned */

static SceUID fb_uid[2];
static void *fb_base[2];
static int cur_fb;
static int native480;               /* 1 = display scales our 480x272 buffer */
static uint32_t prev_buttons;
static int prev_touch;
static volatile int audio_run = 1;
static SceUID audio_thid;

/* ---- worker threads for parallel rasterization ---- */
#define NWORK 2
static SceUID sem_start[NWORK], sem_done;
static void (*job_fn)(int, int);
static int job_n;
static volatile int workers_quit;
static int workers_ok;

static int worker_main(SceSize args, void *argp) {
    int id = *(int *)argp;
    for (;;) {
        sceKernelWaitSema(sem_start[id - 1], 1, NULL);
        if (workers_quit) break;
        job_fn(id, job_n);
        sceKernelSignalSema(sem_done, 1);
    }
    return 0;
}

int plat_num_workers(void) { return workers_ok ? NWORK + 1 : 1; }

void plat_parallel(void (*fn)(int, int), int n) {
    if (!workers_ok || n != NWORK + 1) {
        for (int i = 0; i < n; i++) fn(i, n);
        return;
    }
    job_fn = fn;
    job_n = n;
    for (int i = 0; i < NWORK; i++) sceKernelSignalSema(sem_start[i], 1);
    fn(0, n);
    for (int i = 0; i < NWORK; i++) sceKernelWaitSema(sem_done, 1, NULL);
}

static void start_workers(void) {
    static const int masks[NWORK] = {SCE_KERNEL_CPU_MASK_USER_1, SCE_KERNEL_CPU_MASK_USER_2};
    sem_done = sceKernelCreateSema("fl_done", 0, 0, NWORK, NULL);
    if (sem_done < 0) return;
    for (int i = 0; i < NWORK; i++) {
        sem_start[i] = sceKernelCreateSema("fl_start", 0, 0, 1, NULL);
        if (sem_start[i] < 0) return;
        SceUID th = sceKernelCreateThread("fl_raster", worker_main, 0x10000100, 0x10000, 0, masks[i], NULL);
        if (th < 0) return;
        int id = i + 1;
        sceKernelStartThread(th, sizeof(int), &id);
    }
    workers_ok = 1;
}

/* ---- audio ---- */
static int audio_main(SceSize args, void *argp) {
    (void)args; (void)argp;
    static int16_t buf[2][256 * 2];
    int port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN, 256, 48000, SCE_AUDIO_OUT_MODE_STEREO);
    if (port < 0) return 0;
    int b = 0;
    while (audio_run) {
        audio_mix(buf[b], 256);
        sceAudioOutOutput(port, buf[b]);
        b ^= 1;
    }
    sceAudioOutReleasePort(port);
    return 0;
}

/* ---- display ---- */
static int set_fb(void *base, int w, int h, int pitch) {
    SceDisplayFrameBuf f;
    memset(&f, 0, sizeof(f));
    f.size = sizeof(f);
    f.base = base;
    f.pitch = pitch;
    f.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
    f.width = w;
    f.height = h;
    return sceDisplaySetFrameBuf(&f, SCE_DISPLAY_SETBUF_NEXTFRAME);
}

int plat_init(void) {
    scePowerSetArmClockFrequency(444);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(222);
    scePowerSetGpuXbarClockFrequency(166);

    for (int i = 0; i < 2; i++) {
        fb_uid[i] = sceKernelAllocMemBlock("fl_fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, FB_SIZE, NULL);
        if (fb_uid[i] < 0) return 0;
        sceKernelGetMemBlockBase(fb_uid[i], &fb_base[i]);
        memset(fb_base[i], 0, FB_SIZE);
    }
    /* prefer letting the display hardware upscale 480x272 */
    native480 = set_fb(fb_base[0], 480, 272, 512) >= 0;
    if (!native480) set_fb(fb_base[0], 960, 544, 960);
    cur_fb = 1;

    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
    sceIoMkdir("ux0:data/frontline", 0777);

    audio_init();
    audio_thid = sceKernelCreateThread("fl_audio", audio_main, 0x10000100 - 10, 0x10000, 0, 0, NULL);
    if (audio_thid >= 0) sceKernelStartThread(audio_thid, 0, NULL);
    start_workers();
    return 1;
}

static float axis(unsigned char v) { return ((int)v - 128) / 127.0f; }

void plat_poll(Input *in) {
    SceCtrlData pad;
    memset(&pad, 0, sizeof(pad));
    sceCtrlPeekBufferPositive(0, &pad, 1);
    uint32_t b = 0;
    if (pad.buttons & SCE_CTRL_UP) b |= BTN_UP;
    if (pad.buttons & SCE_CTRL_DOWN) b |= BTN_DOWN;
    if (pad.buttons & SCE_CTRL_LEFT) b |= BTN_LEFT;
    if (pad.buttons & SCE_CTRL_RIGHT) b |= BTN_RIGHT;
    if (pad.buttons & SCE_CTRL_CROSS) b |= BTN_CROSS;
    if (pad.buttons & SCE_CTRL_CIRCLE) b |= BTN_CIRCLE;
    if (pad.buttons & SCE_CTRL_SQUARE) b |= BTN_SQUARE;
    if (pad.buttons & SCE_CTRL_TRIANGLE) b |= BTN_TRIANGLE;
    if (pad.buttons & SCE_CTRL_LTRIGGER) b |= BTN_L;
    if (pad.buttons & SCE_CTRL_RTRIGGER) b |= BTN_R;
    if (pad.buttons & SCE_CTRL_START) b |= BTN_START;
    if (pad.buttons & SCE_CTRL_SELECT) b |= BTN_SELECT;
    in->pressed = b & ~prev_buttons;
    in->buttons = b;
    prev_buttons = b;
    in->lx = axis(pad.lx); in->ly = axis(pad.ly);
    in->rx = axis(pad.rx); in->ry = axis(pad.ry);

    SceTouchData t;
    memset(&t, 0, sizeof(t));
    sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1);
    in->touch_n = t.reportNum > 4 ? 4 : (int)t.reportNum;
    for (int i = 0; i < in->touch_n; i++) {
        in->touch_x[i] = t.report[i].x / 4.0f;   /* 1920x1088 -> 480x272 */
        in->touch_y[i] = t.report[i].y / 4.0f;
    }
    in->touch_tap = in->touch_n > 0 && prev_touch == 0;
    if (in->touch_tap) { in->tap_x = in->touch_x[0]; in->tap_y = in->touch_y[0]; }
    prev_touch = in->touch_n;

    memset(&t, 0, sizeof(t));
    sceTouchPeek(SCE_TOUCH_PORT_BACK, &t, 1);
    in->back_touch = t.reportNum > 0;
}

void plat_present(const uint32_t *px) {
    uint32_t *dst = (uint32_t *)fb_base[cur_fb];
    if (native480) {
        for (int y = 0; y < SCR_H; y++) memcpy(dst + y * 512, px + y * SCR_W, SCR_W * 4);
        set_fb(dst, 480, 272, 512);
    } else {
        for (int y = 0; y < SCR_H; y++) {
            uint32_t *d = dst + (y * 2) * 960;
            const uint32_t *s = px + y * SCR_W;
            for (int x = 0; x < SCR_W; x++) { d[x * 2] = s[x]; d[x * 2 + 1] = s[x]; }
            memcpy(d + 960, d, 960 * 4);
        }
        set_fb(dst, 960, 544, 960);
    }
    sceDisplayWaitVblankStart();
    cur_fb ^= 1;
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
}

double plat_time(void) { return sceKernelGetProcessTimeWide() / 1000000.0; }
int plat_should_quit(void) { return 0; }
const char *plat_save_path(void) { return "ux0:data/frontline/settings.bin"; }

void plat_shutdown(void) {
    audio_run = 0;
    workers_quit = 1;
    sceKernelExitProcess(0);
}
