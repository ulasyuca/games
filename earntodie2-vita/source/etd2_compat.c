/*
 * etd2_compat.c — Earn to Die 2 specific Bionic/Android compatibility:
 *   - the imports not covered by the boilerplate's dynlib (fortify _chk
 *     functions, rwlocks, sigsetjmp, ids, misc stubs)
 *   - AAsset file-descriptor tracking + an OpenSL ES proxy that turns
 *     SL_DATALOCATOR_ANDROIDFD sources (used by cocos2d-x for streaming MP3
 *     music) into SL_DATALOCATOR_URI file paths, which the Vita OpenSL
 *     implementation (libsndfile based) can play.
 *
 * This software may be modified and distributed under the terms
 * of the MIT license. See the LICENSE file for details.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <malloc.h>
#include <pthread.h>
#include <sys/types.h>

#include <SLES/OpenSLES.h>
#include <SLES/OpenSLES_Android.h>

#include "utils/logger.h"
#include <so_util/so_util.h>
#include "etd2_compat.h"

#ifdef USE_SCELIBC_IO
#include <libc_bridge/libc_bridge.h>
#endif

/* ------------------------------------------------------------------ */
/* Fortify (_chk) variants: just call the plain function               */
/* ------------------------------------------------------------------ */

static void *memcpy_chk(void *d, const void *s, size_t n, size_t dl) { (void)dl; return memcpy(d, s, n); }
static char *strcat_chk(char *d, const char *s, size_t dl) { (void)dl; return strcat(d, s); }
static char *strchr_chk(const char *s, int c, size_t sl) { (void)sl; return strchr(s, c); }
static char *strrchr_chk(const char *s, int c, size_t sl) { (void)sl; return strrchr(s, c); }
static char *strcpy_chk(char *d, const char *s, size_t dl) { (void)dl; return strcpy(d, s); }
static size_t strlen_chk(const char *s, size_t sl) { (void)sl; return strlen(s); }
static char *strncpy_chk2(char *d, const char *s, size_t n, size_t dl, size_t sl) { (void)dl; (void)sl; return strncpy(d, s, n); }
static int vsnprintf_chk(char *b, size_t n, int flag, size_t sl, const char *fmt, va_list ap) { (void)flag; (void)sl; return vsnprintf(b, n, fmt, ap); }
static int vsprintf_chk(char *b, int flag, size_t sl, const char *fmt, va_list ap) { (void)flag; (void)sl; return vsprintf(b, fmt, ap); }

extern ssize_t read(int fd, void *buf, size_t n);
static ssize_t read_chk(int fd, void *buf, size_t n, size_t bl) { (void)bl; return read(fd, buf, n); }

/* bionic fd_set is a plain bitmap of 1024 bits */
static void fd_set_chk(int fd, void *set, size_t sz) { if (fd >= 0 && (size_t)fd < sz * 8) ((uint32_t *)set)[fd >> 5] |= 1u << (fd & 31); }
static void fd_clr_chk(int fd, void *set, size_t sz) { if (fd >= 0 && (size_t)fd < sz * 8) ((uint32_t *)set)[fd >> 5] &= ~(1u << (fd & 31)); }
static int fd_isset_chk(int fd, const void *set, size_t sz) { return (fd >= 0 && (size_t)fd < sz * 8) ? (((const uint32_t *)set)[fd >> 5] >> (fd & 31)) & 1 : 0; }

static char *gnu_strerror_r(int e, char *buf, size_t n) {
    snprintf(buf, n, "%s", strerror(e));
    return buf;
}

/* ------------------------------------------------------------------ */
/* Simple stubs                                                         */
/* ------------------------------------------------------------------ */

static int ret0_i(void) { return 0; }
static int retm1_i(void) { return -1; }
static void *ret0_p(void) { return NULL; }
static unsigned getuid_stub(void) { return 10123; }
static void setbuf_stub(void *f, char *b) { (void)f; (void)b; }
static unsigned alarm_stub(unsigned s) { (void)s; return 0; }
static int dladdr_stub(const void *a, void *info) { (void)a; (void)info; return 0; }

static int posix_memalign_impl(void **out, size_t align, size_t size) {
    if (align < sizeof(void *)) align = sizeof(void *);
    void *p = memalign(align, size);
    if (!p) return 12; /* ENOMEM */
    *out = p;
    return 0;
}

static long long strtoll_l_impl(const char *s, char **e, int b, void *loc) { (void)loc; return strtoll(s, e, b); }
static unsigned long long strtoull_l_impl(const char *s, char **e, int b, void *loc) { (void)loc; return strtoull(s, e, b); }
static long double strtold_l_impl(const char *s, char **e, void *loc) { (void)loc; return strtod(s, e); }

/* bionic struct sysinfo (32-bit) */
struct bionic_sysinfo {
    long uptime;
    unsigned long loads[3];
    unsigned long totalram, freeram, sharedram, bufferram, totalswap, freeswap;
    unsigned short procs, pad;
    unsigned long totalhigh, freehigh;
    unsigned int mem_unit;
    char _f[8];
};
static int sysinfo_impl(struct bionic_sysinfo *si) {
    memset(si, 0, sizeof(*si));
    si->totalram = 512u * 1024 * 1024;
    si->freeram = 256u * 1024 * 1024;
    si->procs = 1;
    si->mem_unit = 1;
    return 0;
}

static char *asctime_impl(const void *tm) {
    (void)tm;
    static char buf[] = "Thu Jan  1 00:00:00 2015\n";
    return buf;
}

/* ------------------------------------------------------------------ */
/* pthread_rwlock: the game only needs mutual exclusion; implement it  */
/* as a recursive mutex stored behind a pointer in the bionic struct.  */
/* ------------------------------------------------------------------ */

static pthread_mutex_t rw_init_lock = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t *rw_get(void *rw) {
    pthread_mutex_t **slot = (pthread_mutex_t **)rw;
    if (*slot) return *slot;
    pthread_mutex_lock(&rw_init_lock);
    if (!*slot) {
        pthread_mutexattr_t a;
        pthread_mutexattr_init(&a);
        pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_t *m = (pthread_mutex_t *)malloc(sizeof(pthread_mutex_t));
        pthread_mutex_init(m, &a);
        pthread_mutexattr_destroy(&a);
        *slot = m;
    }
    pthread_mutex_unlock(&rw_init_lock);
    return *slot;
}
static int rwlock_init(void *rw, const void *attr) { (void)attr; *(void **)rw = NULL; rw_get(rw); return 0; }
static int rwlock_destroy(void *rw) {
    pthread_mutex_t **slot = (pthread_mutex_t **)rw;
    if (*slot) { pthread_mutex_destroy(*slot); free(*slot); *slot = NULL; }
    return 0;
}
static int rwlock_lock(void *rw) { return pthread_mutex_lock(rw_get(rw)); }
static int rwlock_unlock(void *rw) { return pthread_mutex_unlock(rw_get(rw)); }

/* ------------------------------------------------------------------ */
/* sigsetjmp / siglongjmp -> setjmp / longjmp (savemask ignored).       */
/* Must be tail jumps so setjmp sees the caller's frame.                */
/* ------------------------------------------------------------------ */
__asm__(
    ".text\n"
    ".align 2\n"
    ".arm\n"
    ".global etd2_sigsetjmp\n"
    ".type etd2_sigsetjmp, %function\n"
    "etd2_sigsetjmp:\n"
    "    ldr r12, =setjmp\n"
    "    bx r12\n"
    ".ltorg\n"
    ".global etd2_siglongjmp\n"
    ".type etd2_siglongjmp, %function\n"
    "etd2_siglongjmp:\n"
    "    ldr r12, =longjmp\n"
    "    bx r12\n"
    ".ltorg\n");
extern int etd2_sigsetjmp(void *env, int savemask);
extern void etd2_siglongjmp(void *env, int val);

/* stdout / stderr data symbols (bionic: FILE* variables) */
static void *bionic_stdout_var;
static void *bionic_stderr_var;

void etd2_compat_init(void) {
#ifdef USE_SCELIBC_IO
    void *f = sceLibcBridge_fopen(DATA_PATH "stdout.txt", "w");
#else
    void *f = fopen(DATA_PATH "stdout.txt", "w");
#endif
    bionic_stdout_var = f;
    bionic_stderr_var = f;
}

/* ------------------------------------------------------------------ */
/* AAsset file descriptors -> paths                                     */
/* ------------------------------------------------------------------ */

#define FD_TRACK 64
static struct { int fd; char path[256]; } fd_paths[FD_TRACK];
static pthread_mutex_t fd_lock = PTHREAD_MUTEX_INITIALIZER;

extern int AAsset_openFileDescriptor(void *asset, off_t *outStart, off_t *outLength);
extern const char *etd2_asset_path(void *asset);   /* from asset_manager.cpp */

static int AAsset_openFileDescriptor_etd2(void *asset, off_t *outStart, off_t *outLength) {
    const char *p = etd2_asset_path(asset);
    char path[256];
    snprintf(path, sizeof(path), "%s", p ? p : "");
    int fd = AAsset_openFileDescriptor(asset, outStart, outLength);
    if (fd >= 0 && path[0]) {
        pthread_mutex_lock(&fd_lock);
        int slot = -1;
        for (int i = 0; i < FD_TRACK; i++) if (fd_paths[i].fd == fd || fd_paths[i].path[0] == 0) { slot = i; break; }
        if (slot < 0) slot = fd % FD_TRACK;
        fd_paths[slot].fd = fd;
        snprintf(fd_paths[slot].path, sizeof(fd_paths[slot].path), "%s", path);
        pthread_mutex_unlock(&fd_lock);
    }
    l_info("AAsset_openFileDescriptor -> fd %d (%s)", fd, path);
    return fd;
}

static int path_for_fd(int fd, char *out, size_t n) {
    int ok = 0;
    pthread_mutex_lock(&fd_lock);
    for (int i = 0; i < FD_TRACK; i++)
        if (fd_paths[i].fd == fd && fd_paths[i].path[0]) { snprintf(out, n, "%s", fd_paths[i].path); ok = 1; break; }
    pthread_mutex_unlock(&fd_lock);
    return ok;
}

/* ------------------------------------------------------------------ */
/* OpenSL ES proxy                                                      */
/*   We wrap the engine object so that CreateAudioPlayer can rewrite    */
/*   ANDROIDFD data sources into URI sources.                           */
/* ------------------------------------------------------------------ */

typedef struct ProxyObject {
    const struct SLObjectItf_ *vtbl;   /* must be first: SLObjectItf points here */
    SLObjectItf real;
} ProxyObject;

typedef struct ProxyEngine {
    const struct SLEngineItf_ *vtbl;
    SLEngineItf real;
} ProxyEngine;

static ProxyObject g_obj;
static ProxyEngine g_eng;
static struct SLObjectItf_ g_obj_vtbl;
static struct SLEngineItf_ g_eng_vtbl;

#define PO(self) (((ProxyObject *)(self))->real)
#define PE(self) (((ProxyEngine *)(self))->real)

static SLresult po_Realize(SLObjectItf self, SLboolean async) { return (*PO(self))->Realize(PO(self), async); }
static SLresult po_Resume(SLObjectItf self, SLboolean async) { return (*PO(self))->Resume(PO(self), async); }
static SLresult po_GetState(SLObjectItf self, SLuint32 *st) { return (*PO(self))->GetState(PO(self), st); }
static SLresult po_RegisterCallback(SLObjectItf self, slObjectCallback cb, void *ctx) { return (*PO(self))->RegisterCallback(PO(self), cb, ctx); }
static void po_AbortAsyncOperation(SLObjectItf self) { (*PO(self))->AbortAsyncOperation(PO(self)); }
static void po_Destroy(SLObjectItf self) { (*PO(self))->Destroy(PO(self)); }
static SLresult po_SetPriority(SLObjectItf self, SLint32 p, SLboolean pre) { return (*PO(self))->SetPriority(PO(self), p, pre); }
static SLresult po_GetPriority(SLObjectItf self, SLint32 *p, SLboolean *pre) { return (*PO(self))->GetPriority(PO(self), p, pre); }
static SLresult po_SetLossOfControlInterfaces(SLObjectItf self, SLint16 n, SLInterfaceID *ids, SLboolean en) { return (*PO(self))->SetLossOfControlInterfaces(PO(self), n, ids, en); }
static SLresult po_GetInterface(SLObjectItf self, const SLInterfaceID iid, void *pInterface) {
    SLresult r = (*PO(self))->GetInterface(PO(self), iid, pInterface);
    if (r == SL_RESULT_SUCCESS && iid == SL_IID_ENGINE) {
        g_eng.real = *(SLEngineItf *)pInterface;
        *(SLEngineItf *)pInterface = (SLEngineItf)&g_eng;
    }
    return r;
}

static SLresult pe_CreateAudioPlayer(SLEngineItf self, SLObjectItf *pPlayer, SLDataSource *src, SLDataSink *snk,
                                     SLuint32 n, const SLInterfaceID *ids, const SLboolean *req) {
    SLDataSource s2;
    SLDataLocator_URI uri;
    static char pathbuf[8][300];
    static int pb;
    if (src && src->pLocator && *(SLuint32 *)src->pLocator == SL_DATALOCATOR_ANDROIDFD) {
        SLDataLocator_AndroidFD *fdl = (SLDataLocator_AndroidFD *)src->pLocator;
        char *p = pathbuf[pb++ & 7];
        if (path_for_fd((int)fdl->fd, p, 300)) {
            l_info("OpenSL: ANDROIDFD %d -> URI %s", (int)fdl->fd, p);
            uri.locatorType = SL_DATALOCATOR_URI;
            uri.URI = (SLchar *)p;
            s2.pLocator = &uri;
            s2.pFormat = src->pFormat;
            src = &s2;
        } else {
            l_error("OpenSL: unknown fd %d for ANDROIDFD source", (int)fdl->fd);
        }
    }
    SLresult r = (*PE(self))->CreateAudioPlayer(PE(self), pPlayer, src, snk, n, ids, req);
    if (r != SL_RESULT_SUCCESS) l_error("OpenSL: CreateAudioPlayer failed: 0x%x", (unsigned)r);
    return r;
}

static SLresult pe_CreateLEDDevice(SLEngineItf s, SLObjectItf *o, SLuint32 id, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->CreateLEDDevice(PE(s), o, id, n, i, r); }
static SLresult pe_CreateVibraDevice(SLEngineItf s, SLObjectItf *o, SLuint32 id, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->CreateVibraDevice(PE(s), o, id, n, i, r); }
static SLresult pe_CreateAudioRecorder(SLEngineItf s, SLObjectItf *o, SLDataSource *a, SLDataSink *b, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->CreateAudioRecorder(PE(s), o, a, b, n, i, r); }
static SLresult pe_CreateMidiPlayer(SLEngineItf s, SLObjectItf *o, SLDataSource *a, SLDataSource *b, SLDataSink *c, SLDataSink *d, SLDataSink *e, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->CreateMidiPlayer(PE(s), o, a, b, c, d, e, n, i, r); }
static SLresult pe_CreateListener(SLEngineItf s, SLObjectItf *o, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->CreateListener(PE(s), o, n, i, r); }
static SLresult pe_Create3DGroup(SLEngineItf s, SLObjectItf *o, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->Create3DGroup(PE(s), o, n, i, r); }
static SLresult pe_CreateOutputMix(SLEngineItf s, SLObjectItf *o, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->CreateOutputMix(PE(s), o, n, i, r); }
static SLresult pe_CreateMetadataExtractor(SLEngineItf s, SLObjectItf *o, SLDataSource *a, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->CreateMetadataExtractor(PE(s), o, a, n, i, r); }
static SLresult pe_CreateExtensionObject(SLEngineItf s, SLObjectItf *o, void *p, SLuint32 id, SLuint32 n, const SLInterfaceID *i, const SLboolean *r) { return (*PE(s))->CreateExtensionObject(PE(s), o, p, id, n, i, r); }
static SLresult pe_QueryNumSupportedInterfaces(SLEngineItf s, SLuint32 id, SLuint32 *n) { return (*PE(s))->QueryNumSupportedInterfaces(PE(s), id, n); }
static SLresult pe_QuerySupportedInterfaces(SLEngineItf s, SLuint32 id, SLuint32 idx, SLInterfaceID *i) { return (*PE(s))->QuerySupportedInterfaces(PE(s), id, idx, i); }
static SLresult pe_QueryNumSupportedExtensions(SLEngineItf s, SLuint32 *n) { return (*PE(s))->QueryNumSupportedExtensions(PE(s), n); }
static SLresult pe_QuerySupportedExtension(SLEngineItf s, SLuint32 idx, SLchar *name, SLint16 *len) { return (*PE(s))->QuerySupportedExtension(PE(s), idx, name, len); }
static SLresult pe_IsExtensionSupported(SLEngineItf s, const SLchar *name, SLboolean *sup) { return (*PE(s))->IsExtensionSupported(PE(s), name, sup); }

static SLresult slCreateEngine_etd2(SLObjectItf *pEngine, SLuint32 numOptions, const SLEngineOption *opts,
                                   SLuint32 numIfaces, const SLInterfaceID *ids, const SLboolean *req) {
    SLObjectItf real = NULL;
    SLresult r = slCreateEngine(&real, numOptions, opts, numIfaces, ids, req);
    l_info("slCreateEngine: 0x%x", (unsigned)r);
    if (r != SL_RESULT_SUCCESS) return r;

    g_obj_vtbl.Realize = po_Realize;
    g_obj_vtbl.Resume = po_Resume;
    g_obj_vtbl.GetState = po_GetState;
    g_obj_vtbl.GetInterface = po_GetInterface;
    g_obj_vtbl.RegisterCallback = po_RegisterCallback;
    g_obj_vtbl.AbortAsyncOperation = po_AbortAsyncOperation;
    g_obj_vtbl.Destroy = po_Destroy;
    g_obj_vtbl.SetPriority = po_SetPriority;
    g_obj_vtbl.GetPriority = po_GetPriority;
    g_obj_vtbl.SetLossOfControlInterfaces = po_SetLossOfControlInterfaces;

    g_eng_vtbl.CreateLEDDevice = pe_CreateLEDDevice;
    g_eng_vtbl.CreateVibraDevice = pe_CreateVibraDevice;
    g_eng_vtbl.CreateAudioPlayer = pe_CreateAudioPlayer;
    g_eng_vtbl.CreateAudioRecorder = pe_CreateAudioRecorder;
    g_eng_vtbl.CreateMidiPlayer = pe_CreateMidiPlayer;
    g_eng_vtbl.CreateListener = pe_CreateListener;
    g_eng_vtbl.Create3DGroup = pe_Create3DGroup;
    g_eng_vtbl.CreateOutputMix = pe_CreateOutputMix;
    g_eng_vtbl.CreateMetadataExtractor = pe_CreateMetadataExtractor;
    g_eng_vtbl.CreateExtensionObject = pe_CreateExtensionObject;
    g_eng_vtbl.QueryNumSupportedInterfaces = pe_QueryNumSupportedInterfaces;
    g_eng_vtbl.QuerySupportedInterfaces = pe_QuerySupportedInterfaces;
    g_eng_vtbl.QueryNumSupportedExtensions = pe_QueryNumSupportedExtensions;
    g_eng_vtbl.QuerySupportedExtension = pe_QuerySupportedExtension;
    g_eng_vtbl.IsExtensionSupported = pe_IsExtensionSupported;

    g_obj.vtbl = &g_obj_vtbl;
    g_obj.real = real;
    g_eng.vtbl = &g_eng_vtbl;
    *pEngine = (SLObjectItf)&g_obj;
    return r;
}

/* ------------------------------------------------------------------ */
/* Table, consulted before the boilerplate's default_dynlib             */
/* ------------------------------------------------------------------ */

so_default_dynlib etd2_dynlib[] = {
    { "__memcpy_chk", (uintptr_t)&memcpy_chk },
    { "__strcat_chk", (uintptr_t)&strcat_chk },
    { "__strchr_chk", (uintptr_t)&strchr_chk },
    { "__strrchr_chk", (uintptr_t)&strrchr_chk },
    { "__strcpy_chk", (uintptr_t)&strcpy_chk },
    { "__strlen_chk", (uintptr_t)&strlen_chk },
    { "__strncpy_chk2", (uintptr_t)&strncpy_chk2 },
    { "__vsnprintf_chk", (uintptr_t)&vsnprintf_chk },
    { "__vsprintf_chk", (uintptr_t)&vsprintf_chk },
    { "__read_chk", (uintptr_t)&read_chk },
    { "__FD_SET_chk", (uintptr_t)&fd_set_chk },
    { "__FD_CLR_chk", (uintptr_t)&fd_clr_chk },
    { "__FD_ISSET_chk", (uintptr_t)&fd_isset_chk },
    { "__gnu_strerror_r", (uintptr_t)&gnu_strerror_r },
    { "__register_atfork", (uintptr_t)&ret0_i },
    { "alarm", (uintptr_t)&alarm_stub },
    { "asctime", (uintptr_t)&asctime_impl },
    { "dladdr", (uintptr_t)&dladdr_stub },
    { "dup2", (uintptr_t)&retm1_i },
    { "execl", (uintptr_t)&retm1_i },
    { "getegid", (uintptr_t)&getuid_stub },
    { "geteuid", (uintptr_t)&getuid_stub },
    { "getgid", (uintptr_t)&getuid_stub },
    { "getuid", (uintptr_t)&getuid_stub },
    { "getnameinfo", (uintptr_t)&retm1_i },
    { "getpwuid", (uintptr_t)&ret0_p },
    { "if_nametoindex", (uintptr_t)&ret0_i },
    { "kill", (uintptr_t)&retm1_i },
    { "mlock", (uintptr_t)&ret0_i },
    { "mprotect", (uintptr_t)&ret0_i },
    { "posix_memalign", (uintptr_t)&posix_memalign_impl },
    { "pthread_rwlock_init", (uintptr_t)&rwlock_init },
    { "pthread_rwlock_destroy", (uintptr_t)&rwlock_destroy },
    { "pthread_rwlock_rdlock", (uintptr_t)&rwlock_lock },
    { "pthread_rwlock_wrlock", (uintptr_t)&rwlock_lock },
    { "pthread_rwlock_unlock", (uintptr_t)&rwlock_unlock },
    { "setbuf", (uintptr_t)&setbuf_stub },
    { "sigsetjmp", (uintptr_t)&etd2_sigsetjmp },
    { "siglongjmp", (uintptr_t)&etd2_siglongjmp },
    { "socketpair", (uintptr_t)&retm1_i },
    { "stdout", (uintptr_t)&bionic_stdout_var },
    { "stderr", (uintptr_t)&bionic_stderr_var },
    { "strtold_l", (uintptr_t)&strtold_l_impl },
    { "strtoll_l", (uintptr_t)&strtoll_l_impl },
    { "strtoull_l", (uintptr_t)&strtoull_l_impl },
    { "sysinfo", (uintptr_t)&sysinfo_impl },
    /* overrides of boilerplate entries */
    { "AAsset_openFileDescriptor", (uintptr_t)&AAsset_openFileDescriptor_etd2 },
    { "slCreateEngine", (uintptr_t)&slCreateEngine_etd2 },
};
const int etd2_dynlib_size = sizeof(etd2_dynlib);
