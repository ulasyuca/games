/*
 * java.c — FalsoJNI implementation for Earn to Die 2 (cocos2d-x 3.16 + FGKit)
 *
 * Implements the Java methods the game's native code calls:
 *   - org.cocos2dx.lib.Cocos2dxHelper (paths, language, UserDefault storage)
 *   - org.cocos2dx.cpp.AndroidUtils (device info)
 *   - JniHelper class loader plumbing
 * Ads, in-app purchases, analytics and Play Games are intentionally left
 * unimplemented: the game treats them as unavailable.
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

#include <falso_jni/FalsoJNI.h>
#include <falso_jni/FalsoJNI_Impl.h>
#include <falso_jni/FalsoJNI_Logger.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/kernel/processmgr.h>

#include "utils/logger.h"
#include "utils/glutil.h"
#include "java_prefs.h"

#define FILES_PATH DATA_PATH "files"

/* ---------------- helpers ---------------- */

static const char *jstr(jstring s) {
    if (!s) return "";
    const char *c = jni->GetStringUTFChars(&jni, s, NULL);
    return c ? c : "";
}
static jstring mkstr(const char *s) { return jni->NewStringUTF(&jni, s); }

/* ---------------- Cocos2dxHelper ---------------- */

static jobject getCocos2dxPackageName(jmethodID id, va_list a) { return mkstr("com.notdoppler.earntodie2"); }
static jobject getCocos2dxWritablePath(jmethodID id, va_list a) { return mkstr(FILES_PATH); }
static jobject getCurrentLanguage(jmethodID id, va_list a) { return mkstr(prefs_language()); }
static jobject getDeviceModel(jmethodID id, va_list a) { return mkstr("PS Vita"); }
static jint getDPI(jmethodID id, va_list a) { return 220; }
static jint getSDKVersion(jmethodID id, va_list a) { return 21; }
static void void_noop(jmethodID id, va_list a) {}
static void terminateProcess(jmethodID id, va_list a) { prefs_flush(); sceKernelExitProcess(0); }

/* UserDefault -> SharedPreferences, persisted by java_prefs.c */
static jboolean getBoolForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); int def = va_arg(a, int);
    const char *v = prefs_get(k);
    return v ? (strcmp(v, "1") == 0 || strcmp(v, "true") == 0) : (jboolean)def;
}
static jint getIntegerForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); int def = va_arg(a, int);
    const char *v = prefs_get(k);
    return v ? (jint)strtol(v, NULL, 10) : def;
}
static jfloat getFloatForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); double def = va_arg(a, double);
    const char *v = prefs_get(k);
    return v ? (jfloat)strtod(v, NULL) : (jfloat)def;
}
static jdouble getDoubleForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); double def = va_arg(a, double);
    const char *v = prefs_get(k);
    return v ? strtod(v, NULL) : def;
}
static jobject getStringForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); jstring def = va_arg(a, jstring);
    const char *v = prefs_get(k);
    return v ? mkstr(v) : (def ? mkstr(jstr(def)) : NULL);
}
static void setBoolForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); int v = va_arg(a, int);
    prefs_set(k, v ? "1" : "0");
}
static void setIntegerForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); int v = va_arg(a, int);
    char b[32]; snprintf(b, sizeof(b), "%d", v); prefs_set(k, b);
}
static void setFloatForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); double v = va_arg(a, double);
    char b[64]; snprintf(b, sizeof(b), "%.9g", v); prefs_set(k, b);
}
static void setDoubleForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); double v = va_arg(a, double);
    char b[64]; snprintf(b, sizeof(b), "%.17g", v); prefs_set(k, b);
}
static void setStringForKey(jmethodID id, va_list a) {
    const char *k = jstr(va_arg(a, jstring)); const char *v = jstr(va_arg(a, jstring));
    prefs_set(k, v);
}
static void deleteValueForKey(jmethodID id, va_list a) { prefs_delete(jstr(va_arg(a, jstring))); }

/* ---------------- AndroidUtils (FGKit) ---------------- */

static jobject getOSVersionString(jmethodID id, va_list a) { return mkstr("5.0"); }
static jobject getAppVersionString(jmethodID id, va_list a) { return mkstr("1.5.6"); }
static jint getDeviceRamMb(jmethodID id, va_list a) { return 512; }
static jint getDeviceOrientation(jmethodID id, va_list a) { return 0; }
static jobject getAndroidID(jmethodID id, va_list a) { return mkstr("5053566974613030"); }
static jobject getInstallerPackage(jmethodID id, va_list a) { return mkstr("com.android.vending"); }
static jobject getPackageCodePath(jmethodID id, va_list a) { return mkstr(DATA_PATH "base.apk"); }
static jobject getSDCardPath(jmethodID id, va_list a) { return mkstr(FILES_PATH); }
static jobject getAppPublicKey(jmethodID id, va_list a) { return mkstr(""); }
static jint getAPIVersion(jmethodID id, va_list a) { return 21; }
static jint ret0_int(jmethodID id, va_list a) { return 0; }
static jboolean ret_false(jmethodID id, va_list a) { return JNI_FALSE; }
static void swapBuffers(jmethodID id, va_list a) { gl_swap(); }

/* java.io.File-ish for getExternalFilesDir()/getFilesDir().getAbsolutePath() */
static jobject getFilesDirObj(jmethodID id, va_list a) { return mkstr(FILES_PATH); }
static jobject getAbsolutePath(jmethodID id, va_list a) { return mkstr(FILES_PATH); }

/* ---------------- JniHelper class loader ---------------- */

static jobject getClassLoader(jmethodID id, va_list a) { return (jobject)0x43434343; }
static jobject loadClass(jmethodID id, va_list a) {
    const char *n = jstr(va_arg(a, jstring));
    char *c = strdup(n);
    for (char *p = c; *p; p++) if (*p == '.') *p = '/';
    return (jobject)c;
}

/* ---------------- tables ---------------- */

enum {
    M_PKG = 1, M_WRITABLE, M_LANG, M_MODEL, M_DPI, M_SDK, M_TERMINATE,
    M_GETBOOL, M_GETINT, M_GETFLOAT, M_GETDOUBLE, M_GETSTRING,
    M_SETBOOL, M_SETINT, M_SETFLOAT, M_SETDOUBLE, M_SETSTRING, M_DELETE,
    M_ANIMINT, M_KEEPON, M_VIBRATE, M_ACC_EN, M_ACC_DIS, M_ACC_INT,
    M_OSVER, M_APPVER, M_RAM, M_ORIENT, M_ANDROIDID, M_INSTALLER, M_CODEPATH, M_SDCARD, M_PUBKEY, M_APIVER,
    M_INS_LM, M_INS_RM, M_INS_LT, M_INS_LB, M_INS_RT, M_INS_RB, M_KEEPSCREEN, M_SWAP,
    M_SCHED_NOTIF, M_CLEAR_NOTIF, M_SIGNEDIN, M_EXTFILES, M_FILESDIR, M_ABSPATH,
    M_CLASSLOADER, M_LOADCLASS,
};

NameToMethodID nameToMethodId[] = {
    { M_PKG, "getCocos2dxPackageName", METHOD_TYPE_OBJECT },
    { M_WRITABLE, "getCocos2dxWritablePath", METHOD_TYPE_OBJECT },
    { M_LANG, "getCurrentLanguage", METHOD_TYPE_OBJECT },
    { M_MODEL, "getDeviceModel", METHOD_TYPE_OBJECT },
    { M_DPI, "getDPI", METHOD_TYPE_INT },
    { M_SDK, "getSDKVersion", METHOD_TYPE_INT },
    { M_TERMINATE, "terminateProcess", METHOD_TYPE_VOID },
    { M_GETBOOL, "getBoolForKey", METHOD_TYPE_BOOLEAN },
    { M_GETINT, "getIntegerForKey", METHOD_TYPE_INT },
    { M_GETFLOAT, "getFloatForKey", METHOD_TYPE_FLOAT },
    { M_GETDOUBLE, "getDoubleForKey", METHOD_TYPE_DOUBLE },
    { M_GETSTRING, "getStringForKey", METHOD_TYPE_OBJECT },
    { M_SETBOOL, "setBoolForKey", METHOD_TYPE_VOID },
    { M_SETINT, "setIntegerForKey", METHOD_TYPE_VOID },
    { M_SETFLOAT, "setFloatForKey", METHOD_TYPE_VOID },
    { M_SETDOUBLE, "setDoubleForKey", METHOD_TYPE_VOID },
    { M_SETSTRING, "setStringForKey", METHOD_TYPE_VOID },
    { M_DELETE, "deleteValueForKey", METHOD_TYPE_VOID },
    { M_ANIMINT, "setAnimationInterval", METHOD_TYPE_VOID },
    { M_KEEPON, "setKeepScreenOn", METHOD_TYPE_VOID },
    { M_VIBRATE, "vibrate", METHOD_TYPE_VOID },
    { M_ACC_EN, "enableAccelerometer", METHOD_TYPE_VOID },
    { M_ACC_DIS, "disableAccelerometer", METHOD_TYPE_VOID },
    { M_ACC_INT, "setAccelerometerInterval", METHOD_TYPE_VOID },
    { M_OSVER, "getOSVersionString", METHOD_TYPE_OBJECT },
    { M_APPVER, "getAppVersionString", METHOD_TYPE_OBJECT },
    { M_RAM, "getDeviceRamMb", METHOD_TYPE_INT },
    { M_ORIENT, "getDeviceOrientation", METHOD_TYPE_INT },
    { M_ANDROIDID, "getAndroidID", METHOD_TYPE_OBJECT },
    { M_INSTALLER, "getInstallerPackage", METHOD_TYPE_OBJECT },
    { M_CODEPATH, "getPackageCodePath", METHOD_TYPE_OBJECT },
    { M_SDCARD, "getSDCardPath", METHOD_TYPE_OBJECT },
    { M_PUBKEY, "getAppPublicKey", METHOD_TYPE_OBJECT },
    { M_APIVER, "getAPIVersion", METHOD_TYPE_INT },
    { M_INS_LM, "getScreenInsetLeftMiddle", METHOD_TYPE_INT },
    { M_INS_RM, "getScreenInsetRightMiddle", METHOD_TYPE_INT },
    { M_INS_LT, "getScreenInsetLeftTop", METHOD_TYPE_INT },
    { M_INS_LB, "getScreenInsetLeftBottom", METHOD_TYPE_INT },
    { M_INS_RT, "getScreenInsetRightTop", METHOD_TYPE_INT },
    { M_INS_RB, "getScreenInsetRightBottom", METHOD_TYPE_INT },
    { M_KEEPSCREEN, "keepScreenOn", METHOD_TYPE_VOID },
    { M_SWAP, "swapBuffers", METHOD_TYPE_VOID },
    { M_SCHED_NOTIF, "scheduleNotification", METHOD_TYPE_VOID },
    { M_CLEAR_NOTIF, "clearNotifications", METHOD_TYPE_VOID },
    { M_SIGNEDIN, "isSignedIn", METHOD_TYPE_BOOLEAN },
    { M_EXTFILES, "getExternalFilesDir", METHOD_TYPE_OBJECT },
    { M_FILESDIR, "getFilesDir", METHOD_TYPE_OBJECT },
    { M_ABSPATH, "getAbsolutePath", METHOD_TYPE_OBJECT },
    { M_CLASSLOADER, "getClassLoader", METHOD_TYPE_OBJECT },
    { M_LOADCLASS, "loadClass", METHOD_TYPE_OBJECT },
};

MethodsBoolean methodsBoolean[] = {
    { M_GETBOOL, getBoolForKey },
    { M_SIGNEDIN, ret_false },
};
MethodsByte methodsByte[] = {};
MethodsChar methodsChar[] = {};
MethodsDouble methodsDouble[] = {
    { M_GETDOUBLE, getDoubleForKey },
};
MethodsFloat methodsFloat[] = {
    { M_GETFLOAT, getFloatForKey },
};
MethodsInt methodsInt[] = {
    { M_DPI, getDPI },
    { M_SDK, getSDKVersion },
    { M_GETINT, getIntegerForKey },
    { M_RAM, getDeviceRamMb },
    { M_ORIENT, getDeviceOrientation },
    { M_APIVER, getAPIVersion },
    { M_INS_LM, ret0_int }, { M_INS_RM, ret0_int }, { M_INS_LT, ret0_int },
    { M_INS_LB, ret0_int }, { M_INS_RT, ret0_int }, { M_INS_RB, ret0_int },
};
MethodsLong methodsLong[] = {};
MethodsObject methodsObject[] = {
    { M_PKG, getCocos2dxPackageName },
    { M_WRITABLE, getCocos2dxWritablePath },
    { M_LANG, getCurrentLanguage },
    { M_MODEL, getDeviceModel },
    { M_GETSTRING, getStringForKey },
    { M_OSVER, getOSVersionString },
    { M_APPVER, getAppVersionString },
    { M_ANDROIDID, getAndroidID },
    { M_INSTALLER, getInstallerPackage },
    { M_CODEPATH, getPackageCodePath },
    { M_SDCARD, getSDCardPath },
    { M_PUBKEY, getAppPublicKey },
    { M_EXTFILES, getFilesDirObj },
    { M_FILESDIR, getFilesDirObj },
    { M_ABSPATH, getAbsolutePath },
    { M_CLASSLOADER, getClassLoader },
    { M_LOADCLASS, loadClass },
};
MethodsShort methodsShort[] = {};
MethodsVoid methodsVoid[] = {
    { M_TERMINATE, terminateProcess },
    { M_SETBOOL, setBoolForKey },
    { M_SETINT, setIntegerForKey },
    { M_SETFLOAT, setFloatForKey },
    { M_SETDOUBLE, setDoubleForKey },
    { M_SETSTRING, setStringForKey },
    { M_DELETE, deleteValueForKey },
    { M_ANIMINT, void_noop }, { M_KEEPON, void_noop }, { M_VIBRATE, void_noop },
    { M_ACC_EN, void_noop }, { M_ACC_DIS, void_noop }, { M_ACC_INT, void_noop },
    { M_KEEPSCREEN, void_noop }, { M_SCHED_NOTIF, void_noop }, { M_CLEAR_NOTIF, void_noop },
    { M_SWAP, swapBuffers },
};

/* ---------------- fields ---------------- */

char WINDOW_SERVICE[] = "window";
const int SDK_INT = 21;

NameToFieldID nameToFieldId[] = {
    { 0, "WINDOW_SERVICE", FIELD_TYPE_OBJECT },
    { 1, "SDK_INT", FIELD_TYPE_INT },
};

FieldsBoolean fieldsBoolean[] = {};
FieldsByte fieldsByte[] = {};
FieldsChar fieldsChar[] = {};
FieldsDouble fieldsDouble[] = {};
FieldsFloat fieldsFloat[] = {};
FieldsInt fieldsInt[] = {
    { 1, SDK_INT },
};
FieldsObject fieldsObject[] = {
    { 0, WINDOW_SERVICE },
};
FieldsLong fieldsLong[] = {};
FieldsShort fieldsShort[] = {};

__FALSOJNI_IMPL_CONTAINER_SIZES
