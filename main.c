/* ROLL - press a button on the Brick, the MicroFreak (plugged in by USB) gets a new random patch.
 * A roll   Y back   X note on/off   Left/Right how   Up/Down how far   B twice to close */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <signal.h>
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <strings.h>
#include <time.h>
#include "draw.h"
#include "log.h"
#include "roll.h"

#define VERSION "1.0"

static uint32_t fb[SCR_W * SCR_H];
static SDL_Renderer *ren;
static SDL_Texture *tex;
static volatile sig_atomic_t stop;
static void on_signal(int s) { (void)s; stop = 1; }

static const Col BG = { 17, 17, 17 }, FG = { 232, 228, 218 }, DIM = { 138, 133, 122 }, ACC = { 224, 160, 64 };

/* ---------- MIDI: the MicroFreak shows up as a raw MIDI device (/dev/snd/midiCxDy) ---------- */
static int midi_fd = -1;
static char midi_name[48] = "";
static char diag_cards[96] = "", diag_usb[96] = "";
static double last_scan = -10;

static void read_small(const char *path, char *out, size_t n)
{
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, (int)n, f)) { size_t l = strlen(out); while (l && (out[l - 1] == '\n' || out[l - 1] == ' ')) out[--l] = 0; }
    fclose(f);
}

/* what the Brick can see, shown on screen and written to the log when no MicroFreak is found */
static void diagnose(void)
{
    char cards[96] = "", usb[96] = "";
    DIR *d = opendir("/proc/asound");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            int n;
            if (sscanf(e->d_name, "card%d", &n) != 1) continue;
            char p[64], id[32];
            snprintf(p, sizeof(p), "/proc/asound/card%d/id", n);
            read_small(p, id, sizeof(id));
            if (strlen(cards) + strlen(id) + 3 < sizeof(cards)) { if (cards[0]) strcat(cards, ", "); strcat(cards, id); }
        }
        closedir(d);
    }
    d = opendir("/sys/bus/usb/devices");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.' || strchr(e->d_name, ':')) continue;
            char p[300], pr[40];
            snprintf(p, sizeof(p), "/sys/bus/usb/devices/%s/product", e->d_name);
            read_small(p, pr, sizeof(pr));
            if (!pr[0] || strstr(pr, "Host Controller") || strstr(pr, "Root Hub")) continue;
            if (strlen(usb) + strlen(pr) + 3 < sizeof(usb)) { if (usb[0]) strcat(usb, ", "); strcat(usb, pr); }
        }
        closedir(d);
    }
    if (strcmp(cards, diag_cards) || strcmp(usb, diag_usb)) {
        snprintf(diag_cards, sizeof(diag_cards), "%s", cards);
        snprintf(diag_usb, sizeof(diag_usb), "%s", usb);
        nlog("no MIDI device. sound cards: [%s]  usb: [%s]", cards, usb);
    }
}

static void midi_close(void) { if (midi_fd >= 0) close(midi_fd); midi_fd = -1; midi_name[0] = 0; }

static void midi_scan(double t)
{
    if (midi_fd >= 0 || t - last_scan < 1.0) return;
    last_scan = t;
    DIR *d = opendir("/dev/snd");
    if (!d) { diagnose(); return; }
    char best[64] = "", best_id[32] = "";
    int best_pref = -1;
    struct dirent *e;
    while ((e = readdir(d))) {
        int card, dev;
        if (sscanf(e->d_name, "midiC%dD%d", &card, &dev) != 2) continue;
        char p[64], id[32];
        snprintf(p, sizeof(p), "/proc/asound/card%d/id", card);
        read_small(p, id, sizeof(id));
        int pref = (strcasestr(id, "freak") || strcasestr(id, "arturia")) ? 2 : 1;
        if (pref > best_pref) { best_pref = pref; snprintf(best, sizeof(best), "/dev/snd/%s", e->d_name); snprintf(best_id, sizeof(best_id), "%s", id); }
    }
    closedir(d);
    if (best_pref < 0) { diagnose(); return; }
    midi_fd = open(best, O_WRONLY);
    if (midi_fd < 0) { nlog("could not open %s", best); diagnose(); return; }
    snprintf(midi_name, sizeof(midi_name), "%s", best_id[0] ? best_id : best);
    nlog("MIDI out: %s (%s)", best, best_id);
}

static void midi_send(const uint8_t *b, int n)
{
    if (midi_fd < 0) return;
    if (write(midi_fd, b, (size_t)n) != n) { nlog("MIDI write failed, will look again"); midi_close(); }
}
static void send_cc(int cc, int v) { uint8_t b[3] = { 0xB0, (uint8_t)cc, (uint8_t)v }; midi_send(b, 3); }
static void send_note(int on) { uint8_t b[3] = { on ? 0x90 : 0x80, 48, (uint8_t)(on ? 100 : 0) }; midi_send(b, 3); }

/* ---------- state ---------- */
static Patch cur, sent, hist[8];
static int hist_n;
static int mode = M_ROLL, wild = 100, audition = 1;
static int gliding;
static Patch g_from, g_to;
static double g_t0;
#define GLIDE_S 5.0
static int note_on;
static double note_off_at;
static double flash;   /* last roll, for the little flash on screen */

static void send_patch(const Patch *p, int all)
{
    for (int i = 0; i < NP; i++)
        if (all || p->v[i] != sent.v[i]) { send_cc(PARAMS[i].cc, p->v[i]); sent.v[i] = p->v[i]; }
}

static void play_note(double t)
{
    if (!audition || midi_fd < 0) return;
    if (note_on) send_note(0);
    send_note(1);
    note_on = 1; note_off_at = t + 0.9;
}

static void do_roll(double t)
{
    if (hist_n < 8) hist[hist_n++] = cur; else { memmove(hist, hist + 1, sizeof(hist) - sizeof(hist[0])); hist[7] = cur; }
    Patch nx;
    roll_next(&cur, &nx, mode, wild);
    if (mode == M_GLIDE) { g_from = cur; g_to = nx; g_t0 = t; gliding = 1; }
    else { cur = nx; gliding = 0; send_patch(&cur, 1); }
    play_note(t);
    flash = t;
}

static void do_back(double t)
{
    if (!hist_n) return;
    cur = hist[--hist_n];
    gliding = 0;
    send_patch(&cur, 1);
    play_note(t);
    flash = t;
}

static void glide_step(double t)
{
    if (!gliding) return;
    float k = (float)((t - g_t0) / GLIDE_S);
    if (k >= 1.f) { k = 1.f; gliding = 0; }
    float e = k * k * (3.f - 2.f * k);
    for (int i = 0; i < NP; i++) {
        float d = (float)(g_to.v[i] - g_from.v[i]) * e;
        cur.v[i] = g_from.v[i] + (int)(d + (d >= 0 ? 0.5f : -0.5f));
    }
    if (k >= 1.f) cur = g_to;
    send_patch(&cur, 0);
}

/* ---------- buttons ---------- */
enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y, B_COUNT };
static double b_asked = -10;
static int running = 1;

static void press(int b, double t)
{
    if (b != B_B) b_asked = -10;
    switch (b) {
    case B_A: do_roll(t); break;
    case B_Y: do_back(t); break;
    case B_X: audition = !audition; if (!audition && note_on) { send_note(0); note_on = 0; } break;
    case B_LEFT:  mode = (mode + M_COUNT - 1) % M_COUNT; break;
    case B_RIGHT: mode = (mode + 1) % M_COUNT; break;
    case B_UP:    if (wild < 100) wild += 10; break;
    case B_DOWN:  if (wild > 10) wild -= 10; break;
    case B_B:
        if (t - b_asked < 2.0) running = 0; else b_asked = t;
        break;
    }
}

/* the Brick's pad: same layout FERRIC uses (A is the right-hand button), and a keyboard for the computer */
static int pad_btn(int s)
{
    switch (s) {
    case SDL_CONTROLLER_BUTTON_DPAD_UP: return B_UP;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN: return B_DOWN;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT: return B_LEFT;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: return B_RIGHT;
    case SDL_CONTROLLER_BUTTON_A: return B_B;
    case SDL_CONTROLLER_BUTTON_B: return B_A;
    case SDL_CONTROLLER_BUTTON_X: return B_Y;
    case SDL_CONTROLLER_BUTTON_Y: return B_X;
    }
    return -1;
}
static int raw_btn(int j)   /* raw joystick buttons, as FERRIC's defaults: A=1 B=0 X=3 Y=2 */
{
    switch (j) { case 1: return B_A; case 0: return B_B; case 3: return B_X; case 2: return B_Y; }
    return -1;
}
static int key_btn(SDL_Keycode k)
{
    switch (k) {
    case SDLK_UP: return B_UP; case SDLK_DOWN: return B_DOWN; case SDLK_LEFT: return B_LEFT; case SDLK_RIGHT: return B_RIGHT;
    case SDLK_RETURN: case SDLK_SPACE: return B_A; case SDLK_ESCAPE: case SDLK_BACKSPACE: return B_B;
    case SDLK_x: return B_X; case SDLK_y: case SDLK_z: return B_Y;
    }
    return -1;
}

/* ---------- screen ---------- */
static void present(void)
{
    SDL_UpdateTexture(tex, NULL, fb, SCR_W * 4);
    int w, h; SDL_GetRendererOutputSize(ren, &w, &h);
    SDL_Rect dst;
    if (w * 3 > h * 4) { dst.h = h; dst.w = h * 4 / 3; } else { dst.w = w; dst.h = w * 3 / 4; }
    dst.x = (w - dst.w) / 2; dst.y = (h - dst.h) / 2;
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, &dst);
    SDL_RenderPresent(ren);
}
static double now_s(void) { return (double)SDL_GetPerformanceCounter() / (double)SDL_GetPerformanceFrequency(); }

static void draw(double t)
{
    char s[96];
    dr_target(fb);
    dr_blend(0, 0, SCR_W, SCR_H, BG, 1);
    dr_text(24, 18, "ROLL", 3, ACC, 1);
    if (midi_fd >= 0) { snprintf(s, sizeof(s), "%s CONNECTED", midi_name); dr_text_r(SCR_W - 24, 26, s, 1, ACC, 1); }
    else dr_text_r(SCR_W - 24, 26, "NO MICROFREAK FOUND", 1, DIM, 1);

    snprintf(s, sizeof(s), G_LEFT " %s " G_RIGHT, MODE_NAME[mode]);
    float fl = flash > 0 && t - flash < 0.25 ? (float)(1.0 - (t - flash) / 0.25) : 0.f;
    dr_text_c(SCR_W / 2, 66, s, 3, col_mix(FG, ACC, fl), 1);
    dr_text_c(SCR_W / 2, 98, MODE_HINT[mode], 1, DIM, 1);

    snprintf(s, sizeof(s), "HOW FAR %d%%", wild);
    dr_text(24, 124, s, 1, DIM, 1);
    dr_blend(140, 126, 300, 5, DIM, 0.35f);
    dr_blend(140, 126, wild * 3, 5, ACC, 1);

    for (int i = 0; i < NP; i++) {
        int y = 150 + i * 17;
        dr_text(24, y, PARAMS[i].name, 1, FG, 1);
        int span = PARAMS[i].hi - PARAMS[i].lo;
        dr_blend(140, y + 2, 300, 4, DIM, 0.35f);
        dr_blend(140, y + 2, span ? (cur.v[i] - PARAMS[i].lo) * 300 / span : 0, 4, i == 0 ? ACC : FG, 1);
        snprintf(s, sizeof(s), "%d", cur.v[i]);
        dr_text_r(SCR_W - 24, y, s, 1, DIM, 1);
    }

    if (midi_fd < 0) {
        snprintf(s, sizeof(s), "CARDS: %.60s", diag_cards[0] ? diag_cards : "NONE");
        dr_text(24, 292, s, 1, DIM, 1);
        snprintf(s, sizeof(s), "USB: %.62s", diag_usb[0] ? diag_usb : "NOTHING PLUGGED IN");
        dr_text(24, 306, s, 1, DIM, 1);
    }
    if (b_asked > 0 && t - b_asked < 2.0) dr_text_c(SCR_W / 2, 326, "PRESS B AGAIN TO CLOSE", 1, ACC, 1);
    else dr_text_c(SCR_W / 2, 326, audition ? "A NOTE PLAYS WITH EACH ROLL" : "NOTE OFF - PLAY THE KEYS YOURSELF", 1, DIM, 1);
    dr_text_c(SCR_W / 2, SCR_H - 34, "A ROLL   Y BACK   X NOTE   B B CLOSE", 1, DIM, 1);
    dr_text_c(SCR_W / 2, SCR_H - 20, G_LEFT G_RIGHT " HOW   " G_UP G_DOWN " HOW FAR", 1, DIM, 1);
    present();
}

int main(void)
{
    signal(SIGINT, on_signal); signal(SIGTERM, on_signal); signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);
    nlog_open("roll-log.txt");
    nlog("ROLL %s", VERSION);
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_JOYSTICK) != 0) { nlog("SDL_Init: %s", SDL_GetError()); return 1; }
    SDL_Window *win = SDL_CreateWindow("ROLL", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, 1024, 768, SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!win) win = SDL_CreateWindow("ROLL", 0, 0, 1024, 768, 0);
    if (!win) { nlog("window: %s", SDL_GetError()); return 1; }
    SDL_ShowCursor(SDL_DISABLE);
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCR_W, SCR_H) : NULL;
    if (!ren || !tex) { nlog("renderer: %s", SDL_GetError()); return 1; }
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        if (SDL_IsGameController(i)) SDL_GameControllerOpen(i);
        else SDL_JoystickOpen(i);
    }
    rng_seed((unsigned)SDL_GetTicks() * 2654435761u + (unsigned)time(NULL));
    roll_start(&cur);
    memset(&sent, -1, sizeof(sent));
    double last_press = -10;

    while (running && !stop) {
        double t = now_s();
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            int b = -1;
            if (e.type == SDL_QUIT) running = 0;
            else if (e.type == SDL_CONTROLLERBUTTONDOWN) b = pad_btn(e.cbutton.button);
            else if (e.type == SDL_JOYBUTTONDOWN && !SDL_IsGameController(e.jbutton.which)) b = raw_btn(e.jbutton.button);
            else if (e.type == SDL_JOYHATMOTION && !SDL_IsGameController(e.jhat.which)) {
                if (e.jhat.value & SDL_HAT_UP) b = B_UP; else if (e.jhat.value & SDL_HAT_DOWN) b = B_DOWN;
                else if (e.jhat.value & SDL_HAT_LEFT) b = B_LEFT; else if (e.jhat.value & SDL_HAT_RIGHT) b = B_RIGHT;
            }
            else if (e.type == SDL_KEYDOWN && !e.key.repeat) b = key_btn(e.key.keysym.sym);
            if (b >= 0 && t - last_press > 0.08) { last_press = t; press(b, t); }
        }
        midi_scan(t);
        glide_step(t);
        if (note_on && t > note_off_at) { send_note(0); note_on = 0; }
        draw(t);
        SDL_Delay(50);   /* 20 frames a second is plenty and keeps the Brick cool */
    }
    if (note_on) send_note(0);
    midi_close();
    nlog("closed");
    nlog_close();
    SDL_Quit();
    return 0;
}
