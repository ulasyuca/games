/*
 * java_prefs.c — persistent key/value store backing cocos2d-x UserDefault
 * (Android SharedPreferences). Saved as an escaped text file.
 */
#include "java_prefs.h"
#include "utils/logger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <psp2/apputil.h>
#include <psp2/system_param.h>
#include <psp2/io/fcntl.h>

#define PREFS_FILE DATA_PATH "prefs.txt"
#define PREFS_TMP  DATA_PATH "prefs.tmp"

typedef struct { char *k, *v; } Entry;
static Entry *ents;
static int nents, capents;
static int dirty;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static int find(const char *k) {
    for (int i = 0; i < nents; i++) if (strcmp(ents[i].k, k) == 0) return i;
    return -1;
}

static void put(const char *k, const char *v) {
    int i = find(k);
    if (i >= 0) {
        if (strcmp(ents[i].v, v) == 0) return;
        free(ents[i].v);
        ents[i].v = strdup(v);
    } else {
        if (nents == capents) {
            capents = capents ? capents * 2 : 64;
            ents = realloc(ents, capents * sizeof(Entry));
        }
        ents[nents].k = strdup(k);
        ents[nents].v = strdup(v);
        nents++;
    }
    dirty = 1;
}

static void unescape(char *s) {
    char *o = s;
    for (; *s; s++) {
        if (*s == '\\' && s[1]) {
            s++;
            *o++ = *s == 'n' ? '\n' : *s == 't' ? '\t' : *s == 'r' ? '\r' : *s;
        } else *o++ = *s;
    }
    *o = 0;
}

static void write_escaped(FILE *f, const char *s) {
    for (; *s; s++) {
        if (*s == '\n') fputs("\\n", f);
        else if (*s == '\t') fputs("\\t", f);
        else if (*s == '\r') fputs("\\r", f);
        else if (*s == '\\') fputs("\\\\", f);
        else fputc(*s, f);
    }
}

void prefs_load(void) {
    FILE *f = fopen(PREFS_FILE, "rb");
    if (!f) { l_info("prefs: no saved preferences yet"); return; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc(n + 1);
    n = (long)fread(buf, 1, n, f);
    buf[n] = 0;
    fclose(f);
    pthread_mutex_lock(&lock);
    char *line = buf;
    while (line && *line) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *tab = strchr(line, '\t');
        if (tab) {
            *tab = 0;
            unescape(line);
            unescape(tab + 1);
            put(line, tab + 1);
        }
        line = nl ? nl + 1 : NULL;
    }
    dirty = 0;
    pthread_mutex_unlock(&lock);
    free(buf);
    l_info("prefs: loaded %d keys", nents);
}

const char *prefs_get(const char *k) {
    pthread_mutex_lock(&lock);
    int i = find(k);
    const char *r = i >= 0 ? ents[i].v : NULL;
    pthread_mutex_unlock(&lock);
    return r;
}

void prefs_set(const char *k, const char *v) {
    pthread_mutex_lock(&lock);
    put(k, v);
    pthread_mutex_unlock(&lock);
}

void prefs_delete(const char *k) {
    pthread_mutex_lock(&lock);
    int i = find(k);
    if (i >= 0) {
        free(ents[i].k); free(ents[i].v);
        ents[i] = ents[--nents];
        dirty = 1;
    }
    pthread_mutex_unlock(&lock);
}

void prefs_flush(void) {
    pthread_mutex_lock(&lock);
    if (!dirty) { pthread_mutex_unlock(&lock); return; }
    FILE *f = fopen(PREFS_TMP, "wb");
    if (f) {
        for (int i = 0; i < nents; i++) {
            write_escaped(f, ents[i].k);
            fputc('\t', f);
            write_escaped(f, ents[i].v);
            fputc('\n', f);
        }
        fclose(f);
        /* atomic-ish replace so a crash mid-write can't lose the save */
        remove(PREFS_FILE);
        rename(PREFS_TMP, PREFS_FILE);
        dirty = 0;
    }
    pthread_mutex_unlock(&lock);
}

const char *prefs_language(void) {
    int lang = SCE_SYSTEM_PARAM_LANG_ENGLISH_US;
    sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &lang);
    switch (lang) {
        case SCE_SYSTEM_PARAM_LANG_JAPANESE: return "ja";
        case SCE_SYSTEM_PARAM_LANG_FRENCH: return "fr";
        case SCE_SYSTEM_PARAM_LANG_SPANISH: return "es";
        case SCE_SYSTEM_PARAM_LANG_GERMAN: return "de";
        case SCE_SYSTEM_PARAM_LANG_ITALIAN: return "it";
        case SCE_SYSTEM_PARAM_LANG_DUTCH: return "nl";
        case SCE_SYSTEM_PARAM_LANG_PORTUGUESE_PT:
        case SCE_SYSTEM_PARAM_LANG_PORTUGUESE_BR: return "pt";
        case SCE_SYSTEM_PARAM_LANG_RUSSIAN: return "ru";
        case SCE_SYSTEM_PARAM_LANG_KOREAN: return "ko";
        case SCE_SYSTEM_PARAM_LANG_CHINESE_T:
        case SCE_SYSTEM_PARAM_LANG_CHINESE_S: return "zh";
        case SCE_SYSTEM_PARAM_LANG_FINNISH: return "fi";
        case SCE_SYSTEM_PARAM_LANG_SWEDISH: return "sv";
        case SCE_SYSTEM_PARAM_LANG_POLISH: return "pl";
        case SCE_SYSTEM_PARAM_LANG_TURKISH: return "tr";
        default: return "en";
    }
}
