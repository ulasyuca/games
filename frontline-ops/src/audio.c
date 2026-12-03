/* Procedural sound effects + a small lock-free mixer (48 kHz stereo). */
#include "game.h"

#define RATE 48000
#define VOICES 24

typedef struct { int16_t *data; int len; } Sample;
static Sample samples[SND_COUNT];

typedef struct { int id, pos; float vl, vr; } Voice;
static Voice voices[VOICES];

typedef struct { int id; float vl, vr; } Cmd;
#define QSIZE 64
static Cmd queue[QSIZE];
static volatile int q_head, q_tail;

static uint32_t rng = 12345;
static float noise(void) { rng = rng * 1664525u + 1013904223u; return ((rng >> 9) & 0xFFFF) / 32768.0f - 1.0f; }

static float *tmpbuf;

static void finish(int id, float *buf, int n, float gain) {
    float peak = 0.0001f;
    for (int i = 0; i < n; i++) if (fabsf(buf[i]) > peak) peak = fabsf(buf[i]);
    float k = gain / peak;
    samples[id].data = (int16_t *)malloc(n * sizeof(int16_t));
    samples[id].len = n;
    for (int i = 0; i < n; i++) samples[id].data[i] = (int16_t)clampf(buf[i] * k * 32000.0f, -32767, 32767);
}

static void gunshot(int id, float len, float lp, float decay, float thump, float tdecay, float gain, float tail) {
    int n = (int)(len * RATE);
    float y = 0, y2 = 0;
    for (int i = 0; i < n; i++) {
        float t = (float)i / RATE;
        float nz = noise();
        y += (nz - y) * lp;
        y2 += (y - y2) * (lp * 0.6f);
        float env = expf(-t * decay);
        float crack = i < RATE / 400 ? nz * 1.5f : 0;
        float body = sinf(2 * M_PI * thump * t * (1.0f - t * 0.8f)) * expf(-t * tdecay) * 0.9f;
        float tl = tail > 0 ? y2 * expf(-t * tail) * 0.35f : 0;
        tmpbuf[i] = (y * 0.75f + y2 * 0.5f) * env + body + crack + tl;
    }
    finish(id, tmpbuf, n, gain);
}

static void tone(int id, const float *freqs, int nf, float seg, float decay, float gain, int square) {
    int n = (int)(seg * nf * RATE);
    for (int i = 0; i < n; i++) {
        float t = (float)i / RATE;
        int k = (int)(t / seg);
        if (k >= nf) k = nf - 1;
        float lt = t - k * seg;
        float ph = sinf(2 * M_PI * freqs[k] * lt);
        if (square) ph = ph > 0 ? 0.6f : -0.6f;
        tmpbuf[i] = ph * expf(-lt * decay) * fminf(1, lt * 400);
    }
    finish(id, tmpbuf, n, gain);
}

static void clicks(int id, const float *times, int nt, float len, float gain) {
    int n = (int)(len * RATE);
    memset(tmpbuf, 0, n * sizeof(float));
    for (int c = 0; c < nt; c++) {
        int st = (int)(times[c] * RATE);
        float hp = 0, prev = 0;
        for (int i = 0; i < RATE / 25 && st + i < n; i++) {
            float t = (float)i / RATE, nz = noise();
            hp = 0.7f * (hp + nz - prev);
            prev = nz;
            tmpbuf[st + i] += (hp * 0.6f + sinf(2 * M_PI * 2400 * t) * 0.4f) * expf(-t * 160);
        }
    }
    finish(id, tmpbuf, n, gain);
}

void audio_init(void) {
    for (int i = 0; i < VOICES; i++) voices[i].id = -1;
    tmpbuf = (float *)malloc(sizeof(float) * RATE * 2);
    gunshot(SND_PISTOL, 0.28f, 0.50f, 26, 150, 30, 0.75f, 0);
    gunshot(SND_RIFLE, 0.38f, 0.55f, 18, 110, 22, 0.85f, 6);
    gunshot(SND_SMG, 0.20f, 0.62f, 34, 160, 34, 0.7f, 0);
    gunshot(SND_SHOTGUN, 0.55f, 0.32f, 9, 75, 11, 0.95f, 5);
    gunshot(SND_SNIPER, 0.95f, 0.45f, 7, 65, 9, 1.0f, 3);
    gunshot(SND_LMG, 0.32f, 0.45f, 21, 100, 22, 0.85f, 7);
    /* knife swish */
    {
        int n = (int)(0.2f * RATE);
        float y = 0;
        for (int i = 0; i < n; i++) {
            float t = (float)i / RATE;
            y += (noise() - y) * (0.05f + t * 2.0f);
            tmpbuf[i] = y * sinf(M_PI * t / 0.2f);
        }
        finish(SND_KNIFE, tmpbuf, n, 0.5f);
    }
    {
        float f[1] = {2600};
        tone(SND_HIT, f, 1, 0.045f, 90, 0.35f, 0);
        float h[2] = {1900, 2900};
        tone(SND_HEADSHOT, h, 2, 0.09f, 25, 0.45f, 0);
        float k[2] = {1500, 900};
        tone(SND_KILL, k, 2, 0.07f, 30, 0.4f, 1);
        float b[1] = {880};
        tone(SND_BLIP, b, 1, 0.09f, 20, 0.35f, 1);
        float s[3] = {660, 880, 1320};
        tone(SND_STREAK, s, 3, 0.11f, 12, 0.45f, 1);
        float u[1] = {65};
        tone(SND_HURT, u, 1, 0.16f, 22, 0.5f, 0);
        float st[1] = {90};
        tone(SND_STEP, st, 1, 0.06f, 60, 0.2f, 0);
    }
    {
        float r[3] = {0.0f, 0.32f, 0.38f};
        clicks(SND_RELOAD, r, 3, 0.5f, 0.45f);
        float e[1] = {0};
        clicks(SND_EMPTY, e, 1, 0.06f, 0.3f);
        float s[2] = {0, 0.06f};
        clicks(SND_SELECT, s, 2, 0.12f, 0.3f);
        float th[1] = {0};
        clicks(SND_THROW, th, 1, 0.1f, 0.2f);
    }
    /* explosion */
    {
        int n = (int)(1.6f * RATE);
        float y = 0, y2 = 0;
        for (int i = 0; i < n; i++) {
            float t = (float)i / RATE;
            y += (noise() - y) * 0.09f;
            y2 += (y - y2) * 0.05f;
            tmpbuf[i] = (y * 0.6f + y2 * 1.6f) * expf(-t * 2.6f) + sinf(2 * M_PI * 46 * t) * expf(-t * 5) * 0.8f
                        + (i < RATE / 100 ? noise() : 0);
        }
        finish(SND_EXPLODE, tmpbuf, n, 1.0f);
    }
    free(tmpbuf);
    tmpbuf = NULL;
}

void snd_play(int id, float vol, float pan) {
    if (id < 0 || id >= SND_COUNT) return;
    float mv = g_settings.volume / 10.0f;
    vol *= mv;
    if (vol < 0.01f) return;
    int next = (q_head + 1) % QSIZE;
    if (next == q_tail) return;   /* queue full */
    queue[q_head].id = id;
    queue[q_head].vl = vol * clampf(1.0f - pan, 0, 1);
    queue[q_head].vr = vol * clampf(1.0f + pan, 0, 1);
    q_head = next;
}

void snd_play_at(int id, V3 pos, float vol) {
    Ent *p = game_player();
    V3 eye = ent_eye(p);
    V3 d = vsub(pos, eye);
    float dist = vlen(d);
    float att = 1.0f / (1.0f + dist * 0.09f);
    if (dist > 70) return;
    V3 r = v3(cosf(p->yaw), 0, -sinf(p->yaw));
    float pan = dist > 0.1f ? vdot(vmul(d, 1.0f / dist), r) * 0.7f : 0;
    snd_play(id, vol * att, pan);
}

void audio_mix(int16_t *out, int frames) {
    while (q_tail != q_head) {
        Cmd c = queue[q_tail];
        q_tail = (q_tail + 1) % QSIZE;
        int slot = -1, oldest = -1, op = -1;
        for (int i = 0; i < VOICES; i++) {
            if (voices[i].id < 0 || !samples[voices[i].id].data) { slot = i; break; }
            if (voices[i].pos > op) { op = voices[i].pos; oldest = i; }
        }
        if (slot < 0) slot = oldest;
        voices[slot].id = c.id;
        voices[slot].pos = 0;
        voices[slot].vl = c.vl;
        voices[slot].vr = c.vr;
    }
    for (int f = 0; f < frames; f++) {
        float l = 0, r = 0;
        for (int i = 0; i < VOICES; i++) {
            Voice *v = &voices[i];
            if (v->id < 0) continue;
            Sample *s = &samples[v->id];
            if (!s->data || v->pos >= s->len) { v->id = -1; continue; }
            float x = s->data[v->pos++];
            l += x * v->vl;
            r += x * v->vr;
        }
        /* soft clip */
        l = l / 32768.0f; r = r / 32768.0f;
        l = l / (1.0f + fabsf(l) * 0.6f);
        r = r / (1.0f + fabsf(r) * 0.6f);
        out[f * 2] = (int16_t)clampf(l * 32767.0f * 1.3f, -32767, 32767);
        out[f * 2 + 1] = (int16_t)clampf(r * 32767.0f * 1.3f, -32767, 32767);
    }
}

void audio_reset_voices(void) {
    for (int i = 0; i < VOICES; i++) voices[i].id = -1;
}
