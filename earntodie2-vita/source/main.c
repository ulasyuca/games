/*
 * main.c — Earn to Die 2 loader for PS Vita
 *
 * Boots the Android cocos2d-x 3.16 engine inside the game's .so the same way
 * Cocos2dxActivity/Cocos2dxRenderer do on Android, then drives it every frame
 * with Vita input (front touch + buttons mapped onto the on-screen HUD).
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

#include "utils/init.h"
#include "utils/glutil.h"
#include "utils/logger.h"
#include "java_prefs.h"

#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include <psp2/io/stat.h>

#include "reimpl/controls.h"
#include <falso_jni/FalsoJNI.h>
#include <so_util/so_util.h>

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

int _newlib_heap_size_user = 256 * 1024 * 1024;

#ifdef USE_SCELIBC_IO
int sceLibcHeapSize = 24 * 1024 * 1024;
#endif

so_module so_mod;

#define SCREEN_W 960
#define SCREEN_H 544

/* ---- engine entry points ---- */
static jint (*JNI_OnLoad_)(JavaVM *vm, void *reserved);
static void (*nativeSetApkPath)(JNIEnv *, jobject, jstring);
static void (*nativeSetContext)(JNIEnv *, jobject, jobject, jobject);
static void (*nativeSetAudioDeviceInfo)(JNIEnv *, jobject, jboolean, jint, jint);
static void (*nativeInit)(JNIEnv *, jobject, jint, jint);
static void (*nativeRender)(JNIEnv *, jobject);
static void (*nativeOnResume)(JNIEnv *, jobject);
static void (*nativeTouchesBegin)(JNIEnv *, jobject, jint, jfloat, jfloat);
static void (*nativeTouchesEnd)(JNIEnv *, jobject, jint, jfloat, jfloat);
static void (*nativeTouchesMove)(JNIEnv *, jobject, jintArray, jfloatArray, jfloatArray);
static jboolean (*nativeKeyEvent)(JNIEnv *, jobject, jint, jboolean);

static void *sym(const char *name, int required) {
    void *p = (void *)so_symbol(&so_mod, name);
    if (!p) {
        if (required) l_fatal("missing engine symbol %s", name);
        else l_warn("missing engine symbol %s", name);
    }
    return p;
}

/* ---- touch helpers ---- */
static jintArray move_ids;
static jfloatArray move_xs, move_ys;

static void touch_begin(int id, float x, float y) { nativeTouchesBegin(&jni, NULL, id, x, y); }
static void touch_end(int id, float x, float y) { nativeTouchesEnd(&jni, NULL, id, x, y); }
static void touch_move(int id, float x, float y) {
    jint i = id;
    jfloat fx = x, fy = y;
    jni->SetIntArrayRegion(&jni, move_ids, 0, 1, &i);
    jni->SetFloatArrayRegion(&jni, move_xs, 0, 1, &fx);
    jni->SetFloatArrayRegion(&jni, move_ys, 0, 1, &fy);
    nativeTouchesMove(&jni, NULL, move_ids, move_xs, move_ys);
}

/* ---- virtual HUD buttons (positions in 960x544 screen pixels) ---- */
enum { VB_ACCEL, VB_BOOST, VB_LEFT, VB_RIGHT, VB_COUNT };
static const char *vb_names[VB_COUNT] = {"accelerate", "boost", "tilt_back", "tilt_forward"};
static float vb_x[VB_COUNT] = {832, 922, 59, 163};
static float vb_y[VB_COUNT] = {486, 416, 424, 498};
static int vb_down[VB_COUNT];

#define CONTROLS_FILE DATA_PATH "controls.txt"

static void load_controls(void) {
    FILE *f = fopen(CONTROLS_FILE, "r");
    if (!f) {
        f = fopen(CONTROLS_FILE, "w");
        if (f) {
            fprintf(f, "# Screen positions (960x544) the Vita buttons press on the touch HUD.\n");
            fprintf(f, "# Edit and restart the game to adjust.\n");
            for (int i = 0; i < VB_COUNT; i++) fprintf(f, "%s %d %d\n", vb_names[i], (int)vb_x[i], (int)vb_y[i]);
            fclose(f);
        }
        return;
    }
    char line[128], name[64];
    int x, y;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#') continue;
        if (sscanf(line, "%63s %d %d", name, &x, &y) == 3)
            for (int i = 0; i < VB_COUNT; i++)
                if (strcmp(name, vb_names[i]) == 0) { vb_x[i] = x; vb_y[i] = y; }
    }
    fclose(f);
    l_info("controls loaded");
}

static void vbutton(int i, int pressed) {
    int id = 200 + i;
    if (pressed && !vb_down[i]) touch_begin(id, vb_x[i], vb_y[i]);
    else if (!pressed && vb_down[i]) touch_end(id, vb_x[i], vb_y[i]);
    vb_down[i] = pressed;
}

/* Android key codes understood by cocos2d-x's nativeKeyEvent */
#define AKEYCODE_BACK 4
#define AKEYCODE_DPAD_UP 19
#define AKEYCODE_DPAD_DOWN 20
#define AKEYCODE_DPAD_LEFT 21
#define AKEYCODE_DPAD_RIGHT 22
#define AKEYCODE_DPAD_CENTER 23

static void key(uint32_t now, uint32_t old, uint32_t mask, int code) {
    if ((now & mask) && !(old & mask)) nativeKeyEvent(&jni, NULL, code, JNI_TRUE);
    else if (!(now & mask) && (old & mask)) nativeKeyEvent(&jni, NULL, code, JNI_FALSE);
}

static void handle_input(void) {
    static uint32_t old;
    static int last_id[SCE_TOUCH_MAX_REPORT];
    static float last_x[SCE_TOUCH_MAX_REPORT], last_y[SCE_TOUCH_MAX_REPORT];
    static int last_n;

    SceCtrlData pad;
    memset(&pad, 0, sizeof(pad));
    sceCtrlPeekBufferPositive(0, &pad, 1);
    uint32_t b = pad.buttons;
    int lx = (int)pad.lx - 128;

    /* driving controls -> touch HUD */
    vbutton(VB_ACCEL, (b & (SCE_CTRL_RTRIGGER | SCE_CTRL_CROSS)) != 0);
    vbutton(VB_BOOST, (b & (SCE_CTRL_SQUARE | SCE_CTRL_TRIANGLE)) != 0);
    vbutton(VB_LEFT, (b & (SCE_CTRL_LEFT | SCE_CTRL_LTRIGGER)) != 0 || lx < -50);
    vbutton(VB_RIGHT, (b & SCE_CTRL_RIGHT) != 0 || lx > 50);

    /* Circle / Start = Android back button (pause / back in menus) */
    key(b, old, SCE_CTRL_CIRCLE | SCE_CTRL_START, AKEYCODE_BACK);
    old = b;

    /* real front touch screen */
    SceTouchData t;
    memset(&t, 0, sizeof(t));
    sceTouchPeek(SCE_TOUCH_PORT_FRONT, &t, 1);
    int n = t.reportNum > SCE_TOUCH_MAX_REPORT ? SCE_TOUCH_MAX_REPORT : (int)t.reportNum;
    /* ended touches */
    for (int i = 0; i < last_n; i++) {
        int found = 0;
        for (int j = 0; j < n; j++) if (t.report[j].id == last_id[i]) found = 1;
        if (!found) touch_end(last_id[i], last_x[i], last_y[i]);
    }
    /* new / moved touches */
    for (int j = 0; j < n; j++) {
        float x = t.report[j].x * (float)SCREEN_W / 1920.0f;
        float y = t.report[j].y * (float)SCREEN_H / 1088.0f;
        int id = t.report[j].id;
        int was = 0;
        for (int i = 0; i < last_n; i++) if (last_id[i] == id) was = 1;
        if (was) touch_move(id, x, y);
        else touch_begin(id, x, y);
        last_id[j] = id;
        last_x[j] = x;
        last_y[j] = y;
    }
    last_n = n;
}

int main() {
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceIoMkdir(DATA_PATH, 0777);
    sceIoMkdir(DATA_PATH "files", 0777);

    soloader_init_all();
    l_success("Earn to Die 2 loader: init done");

    prefs_load();
    load_controls();

    JNI_OnLoad_ = sym("JNI_OnLoad", 1);
    nativeSetApkPath = sym("Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetApkPath", 1);
    nativeSetContext = sym("Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetContext", 0);
    nativeSetAudioDeviceInfo = sym("Java_org_cocos2dx_lib_Cocos2dxHelper_nativeSetAudioDeviceInfo", 0);
    nativeInit = sym("Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeInit", 1);
    nativeRender = sym("Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeRender", 1);
    nativeOnResume = sym("Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeOnResume", 0);
    nativeTouchesBegin = sym("Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesBegin", 1);
    nativeTouchesEnd = sym("Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesEnd", 1);
    nativeTouchesMove = sym("Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeTouchesMove", 1);
    nativeKeyEvent = sym("Java_org_cocos2dx_lib_Cocos2dxRenderer_nativeKeyEvent", 1);

    l_info("calling JNI_OnLoad");
    JNI_OnLoad_(&jvm, NULL);

    l_info("Cocos2dxHelper init");
    nativeSetApkPath(&jni, NULL, jni->NewStringUTF(&jni, DATA_PATH "base.apk"));
    if (nativeSetContext) nativeSetContext(&jni, NULL, (jobject)0x42424242, (jobject)0x44444444);
    if (nativeSetAudioDeviceInfo) nativeSetAudioDeviceInfo(&jni, NULL, JNI_TRUE, 48000, 256);

    move_ids = jni->NewIntArray(&jni, 1);
    move_xs = jni->NewFloatArray(&jni, 1);
    move_ys = jni->NewFloatArray(&jni, 1);

    l_info("GL init");
    gl_init();

    l_info("Cocos2dxRenderer.nativeInit(%d, %d)", SCREEN_W, SCREEN_H);
    nativeInit(&jni, NULL, SCREEN_W, SCREEN_H);
    l_success("engine started, entering main loop");

    int frame = 0;
    while (1) {
        handle_input();
        nativeRender(&jni, NULL);
        gl_swap();
        if (++frame % 120 == 0) prefs_flush();
        if (frame == 1 || frame == 60 || frame == 600) l_info("frame %d rendered", frame);
    }

    sceKernelExitDeleteThread(0);
    return 0;
}

/* Input is polled on the main (GL) thread in handle_input(); the
 * boilerplate's controls thread callbacks are intentionally unused. */
void controls_handler_key(int32_t keycode, ControlsAction action) {}
void controls_handler_touch(int32_t id, float x, float y, ControlsAction action) {}
void controls_handler_analog(ControlsStickId which, float x, float y, ControlsAction action) {}
