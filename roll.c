#include <math.h>
#include <stdint.h>
#include "roll.h"

/* Ranges are chosen so a random patch is usually playable:
 * the filter never closes all the way, resonance mostly stays low,
 * and the cycling envelope leans short. */
const Param PARAMS[NP] = {
    { "TYPE",      9,   0, 127, 1.0f },
    { "WAVE",      10,  0, 127, 1.0f },
    { "TIMBRE",    12,  0, 127, 1.0f },
    { "SHAPE",     13,  0, 127, 1.0f },
    { "CUTOFF",    23, 40, 127, 0.6f },
    { "RESONANCE", 83,  0, 100, 2.5f },
    { "CYC RISE",  102, 0, 127, 1.6f },
    { "CYC FALL",  103, 0, 127, 1.6f },
};

const char *MODE_NAME[M_COUNT] = { "ROLL", "KEEP TYPE", "DRIFT", "DICE", "GLIDE" };
const char *MODE_HINT[M_COUNT] = {
    "A WHOLE NEW SOUND, EVERYTHING CHANGES",
    "NEW SOUND ON THE SAME OSCILLATOR TYPE",
    "SMALL STEPS AWAY FROM WHAT YOU HAVE",
    "THE DICE PICK 1 TO 3 KNOBS TO CHANGE",
    "SLOWLY MELTS INTO A NEW SOUND",
};

static uint32_t st = 2463534242u;
void rng_seed(unsigned s) { st = s ? s : 2463534242u; }
float rng_f(void)
{
    st ^= st << 13; st ^= st >> 17; st ^= st << 5;
    return (float)(st >> 8) / 16777216.f;
}

static int clampp(int i, int v) { return v < PARAMS[i].lo ? PARAMS[i].lo : v > PARAMS[i].hi ? PARAMS[i].hi : v; }

static int fresh(int i)
{
    const Param *p = &PARAMS[i];
    float u = powf(rng_f(), p->bias);
    return p->lo + (int)(u * (float)(p->hi - p->lo) + 0.5f);
}

/* move from a toward b by k (0..1) */
static int toward(int a, int b, float k) { return a + (int)((float)(b - a) * k + (b > a ? 0.5f : -0.5f)); }

void roll_start(Patch *p)
{
    static const int s[NP] = { 0, 64, 64, 64, 100, 20, 30, 30 };
    for (int i = 0; i < NP; i++) p->v[i] = s[i];
}

void roll_next(const Patch *cur, Patch *out, int mode, int wild)
{
    float w = (float)(wild < 10 ? 10 : wild > 100 ? 100 : wild) / 100.f;
    *out = *cur;
    switch (mode) {
    case M_ROLL:
        for (int i = 0; i < NP; i++) out->v[i] = toward(cur->v[i], fresh(i), w);
        break;
    case M_KEEP: case M_GLIDE:
        for (int i = 1; i < NP; i++) out->v[i] = toward(cur->v[i], fresh(i), w);
        break;
    case M_DRIFT:
        for (int i = 1; i < NP; i++) out->v[i] = toward(cur->v[i], fresh(i), w * 0.25f);
        break;
    case M_DICE: {
        int n = 1 + (int)(rng_f() * 3.f);
        int done[NP] = { 0 };
        while (n > 0) {
            int i = (int)(rng_f() * (float)NP);
            if (i >= NP || done[i]) continue;
            done[i] = 1; n--;
            out->v[i] = toward(cur->v[i], fresh(i), w);
        }
        break; }
    }
    for (int i = 0; i < NP; i++) out->v[i] = clampp(i, out->v[i]);
}
