/* ROLL - what a random MicroFreak patch is made of (no screen, no MIDI: easy to test) */
#ifndef ROLL_H
#define ROLL_H

#define NP 8

typedef struct { const char *name; int cc, lo, hi; float bias; } Param;
extern const Param PARAMS[NP];

enum { M_ROLL, M_KEEP, M_DRIFT, M_DICE, M_GLIDE, M_COUNT };
extern const char *MODE_NAME[M_COUNT];
extern const char *MODE_HINT[M_COUNT];

typedef struct { int v[NP]; } Patch;

void  rng_seed(unsigned s);
float rng_f(void);                       /* 0 <= x < 1 */
void  roll_start(Patch *p);              /* a plain, safe patch to begin from */
/* the next patch from the current one. wild is 10..100 (how far it moves) */
void  roll_next(const Patch *cur, Patch *out, int mode, int wild);

#endif
