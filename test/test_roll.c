#include <stdio.h>
#include <string.h>
#include "../roll.h"
static int fails;
static void check(const char *what, int ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }
int main(void)
{
    rng_seed(12345);
    Patch cur, nx;
    roll_start(&cur);
    int inrange = 1, keeptype = 1, cutoff_ok = 1, res_low = 0, total = 0, changed_dice = 1, drift_small = 1;
    for (int mode = 0; mode < M_COUNT; mode++) {
        for (int n = 0; n < 5000; n++) {
            roll_next(&cur, &nx, mode, 100);
            for (int i = 0; i < NP; i++) {
                if (nx.v[i] < PARAMS[i].lo || nx.v[i] > PARAMS[i].hi || nx.v[i] > 127 || nx.v[i] < 0) inrange = 0;
            }
            if (nx.v[4] < 40) cutoff_ok = 0;
            if ((mode == M_KEEP || mode == M_DRIFT || mode == M_GLIDE) && nx.v[0] != cur.v[0]) keeptype = 0;
            if (mode == M_DICE) { int c = 0; for (int i = 0; i < NP; i++) c += nx.v[i] != cur.v[i]; if (c > 3) changed_dice = 0; }
            if (mode == M_DRIFT) for (int i = 1; i < NP; i++) { int d = nx.v[i] - cur.v[i]; if (d < 0) d = -d; if (d > 40) drift_small = 0; }
            if (mode == M_ROLL) { total++; if (nx.v[5] < 40) res_low++; }
            cur = nx;
        }
    }
    check("every value stays inside its range", inrange);
    check("filter cutoff never closes below 40", cutoff_ok);
    check("KEEP TYPE, DRIFT and GLIDE leave the type alone", keeptype);
    check("DICE changes at most 3 knobs", changed_dice);
    check("DRIFT steps are small", drift_small);
    printf("  resonance under 40 in %d%% of rolls\n", res_low * 100 / total);
    check("resonance mostly stays low (over 60% under 40)", res_low * 100 / total > 60);
    /* 22 oscillator types: all of them should turn up */
    int seen[128] = { 0 }, kinds = 0;
    roll_start(&cur);
    for (int n = 0; n < 3000; n++) { roll_next(&cur, &nx, M_ROLL, 100); seen[nx.v[0]] = 1; }
    for (int i = 0; i < 128; i++) kinds += seen[i];
    check("type values spread over the whole range", kinds > 100);
    printf(fails ? "FAILED\n" : "all good\n");
    return fails != 0;
}
