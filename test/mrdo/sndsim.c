// sndsim.c -- the ways Mr. Do!'s sound could reach the console, rendered at
// 48 kHz for sndcmp.c to set against MAME's -wavwrite (soundcmp.sh).
//
//   sndsim board PSGLOG OUT.wav     the board's two SN76489s (4.1 MHz, 0.5 each, as
//                                   mrdo.cpp mixes them) from a PSG log (md_host -psg,
//                                   or mddump.lua's): this file's chips against MAME's
//   sndsim tones LISTPSG OUT.wav    the console's SN76489A (3,579,545 Hz) from the
//                                   lists' PSG bytes (cart_host -psg): the plugin's way
//   sndsim dac PSGLOG OUT.wav [G]   the board's sound as samples, 100 a list (5,992 a
//                                   second), through three tones parked at a period of
//                                   1, their attenuators summed (Donkey Kong's way)
//   sndsim mix PSGLOG OUT.wav [G]   the two loudest of the board's tones as two of the
//                                   console's (as the plugin maps three), the other four
//                                   as samples through the third, parked
//
// The chips are MAME 0.288's sn76496.cpp: the counters stepped every 16
// clocks, the output each step's, box-averaged to 48 kHz. A write lands at
// the first step at or after its time (3.9 us at most late). A parked tone
// (period 1) toggles every step, so it sounds as half its volume, steady.
// For dac and mix, the samples are the board's sound averaged over each
// sample's time, its DC taken off (a pole at 15 Hz), times G (1), through
// a soft knee from 3/4 of the DAC's half swing, then the nearest level;
// the three attenuators are written 52 T apart, as the kernel writes them,
// so their partial sums are in the sound. Each prints what it costs a list.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mdsnd.h"

#define OUT_RATE 48000
#define CV_CLOCK 3579545.0
#define LIST_T 59736.0                  // a list: 262 lines of 228 T
#define LIST_S (LIST_T / CV_CLOCK)
#define PCM_N 100                       // dac, mix: samples a list
#define PCM_S (LIST_S / PCM_N)
#define C_PSG 75                        // the kernel's costs (cvframes.h)
#define C_PSG_BYTE 52
#define C_RUN 106                       // a VRAM run broken for a sample: its header again

// ---- MAME's sn76496 (the tones: the game never uses the noise) ----
typedef struct { int reg[8], last, period[3], count[3], output[3], volume[3]; } chip_t;
static double vol[16];                  // MAME's table, as a fraction of 32768

static void chip_init(chip_t *c) {
    memset(c, 0, sizeof *c);
    for (int i = 0; i < 3; i++) { c->period[i] = 0x400; c->volume[i] = 0; }
}

static void chip_write(chip_t *c, int data) {
    int r;
    if (data & 0x80) {
        r = (data & 0x70) >> 4;
        c->last = r;
        c->reg[r] = (c->reg[r] & 0x3f0) | (data & 0x0f);
    } else r = c->last;
    if (r == 0 || r == 2 || r == 4) {
        if (!(data & 0x80)) c->reg[r] = (c->reg[r] & 0x0f) | ((data & 0x3f) << 4);
        c->period[r >> 1] = c->reg[r] ? c->reg[r] : 0x400;
    } else {
        if (r & 1 && r < 7) c->volume[r >> 1] = data & 0x0f;
        if (!(data & 0x80)) c->reg[r] = (c->reg[r] & 0x3f0) | (data & 0x0f);
    }
}

// one step (16 clocks): the output after it, of the tones in mask
static double chip_step(chip_t *c, int mask) {
    double out = 0;
    for (int i = 0; i < 3; i++) {
        if (--c->count[i] <= 0) { c->output[i] ^= 1; c->count[i] = c->period[i]; }
        if (c->output[i] && (mask >> i & 1)) out += vol[c->volume[i]];
    }
    return out;
}

// ---- box averages: a signal as levels held over times ----
typedef struct { double per, acc, t; double *x; long n, max; } bins_t;

static void hold(bins_t *b, double level, double dt) {
    while (dt > 1e-15) {
        double take = b->per - b->t < dt ? b->per - b->t : dt;
        b->acc += level * take;
        b->t += take;
        dt -= take;
        if (b->t >= b->per - 1e-15) {
            if (b->n == b->max) b->x = realloc(b->x, sizeof(double) * (size_t)(b->max = b->max ? 2 * b->max : 1 << 18));
            b->x[b->n++] = b->acc / b->per;
            b->acc = b->t = 0;
        }
    }
}

static bins_t out = {.per = 1.0 / OUT_RATE};

static void write_wav(const char *name) {
    FILE *f = fopen(name, "wb");
    if (!f) { perror(name); exit(2); }
    uint32_t n = (uint32_t)out.n, bytes = n * 2, v[] = {36 + bytes, OUT_RATE, OUT_RATE * 2, bytes};
    uint8_t h[44];
    memcpy(h, "RIFF....WAVEfmt \x10\0\0\0\1\0\1\0........\2\0\x10\0data....", 44);
    memcpy(h + 4, &v[0], 4); memcpy(h + 24, &v[1], 4); memcpy(h + 28, &v[2], 4); memcpy(h + 40, &v[3], 4);
    fwrite(h, 1, 44, f);
    for (uint32_t i = 0; i < n; i++) {
        double x = out.x[i] * 32767;
        int16_t s = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : lrint(x));
        fwrite(&s, 2, 1, f);
    }
    fclose(f);
}

// ---- the board, from a PSG log ----
typedef struct { int chip, data; double t; } ev_t;
static ev_t *evs;
static long n_evs, next_ev;
static chip_t board[2];
static double board_t;                  // the board's time: its steps so far
#define MD_STEP (16.0 / MD_CLOCK)       // (md.h's clock, 4.1 MHz)

static void read_psglog(const char *name) {
    FILE *f = fopen(name, "r");
    if (!f) { perror(name); exit(2); }
    long cap = 0;
    int chip, data;
    unsigned long long sec;
    long long atto;
    while (fscanf(f, "%d %x %llu %lld", &chip, &data, &sec, &atto) == 4) {
        if (n_evs == cap) evs = realloc(evs, sizeof(ev_t) * (size_t)(cap = cap ? 2 * cap : 65536));
        evs[n_evs++] = (ev_t){chip, data, (double)sec + (double)atto * 1e-18};
    }
    fclose(f);
    chip_init(&board[0]);
    chip_init(&board[1]);
}

// a step of both chips (their tones in mask[chip]): the writes due first; the level after
static double board_step(const int mask[2]) {
    while (next_ev < n_evs && evs[next_ev].t <= board_t) { chip_write(&board[evs[next_ev].chip], evs[next_ev].data); next_ev++; }
    board_t += MD_STEP;
    return 0.5 * chip_step(&board[0], mask[0]) + 0.5 * chip_step(&board[1], mask[1]);
}

// ---- the samples through parked tones ----
static double knee(double x, double top) {      // soft above 3/4 of top
    double k = 0.75 * top, a = fabs(x);
    if (a <= k) return x;
    double y = k + (top - k) * tanh((a - k) / (top - k));
    return x < 0 ? -y : y;
}

// a high-pass for the samples' DC (a pole at 15 Hz), kept per use
typedef struct { double y, px; } hp_t;
static double highpass(hp_t *h, double x) {
    static double a;
    if (!a) a = exp(-2 * M_PI * 15 * PCM_S);
    h->y = a * (h->y + x - h->px);
    h->px = x;
    return h->y;
}

// the 3-tone DAC: each of 512 levels from 0 to three channels' full
// level, the triple nearest it (written tone 0, 1, 2)
static int dac_table[512];
static double dac_top;
static double parked(int a0, int a1, int a2) { return 0.5 * (vol[a0] + vol[a1] + vol[a2]); }
static void dac_init(void) {
    dac_top = parked(0, 0, 0);
    for (int i = 0; i < 512; i++) {
        double want = dac_top * i / 511, bd = 1e30;
        for (int t = 0; t < 4096; t++) {
            double d = fabs(parked(t >> 8, (t >> 4) & 15, t & 15) - want);
            if (d < bd) { bd = d; dac_table[i] = t; }
        }
    }
}

static int nearest_att(double want) {           // one parked channel
    int best = 15;
    double bd = 1e30;
    for (int a = 0; a < 16; a++) {
        double d = fabs(0.5 * vol[a] - want);
        if (d < bd) { bd = d; best = a; }
    }
    return best;
}

static void dac(double gain) {
    static const int all[2] = {7, 7};
    bins_t pcm = {.per = PCM_S};
    double end = evs[n_evs - 1].t + 0.5;
    while (board_t < end) hold(&pcm, board_step(all), MD_STEP);
    dac_init();
    hp_t h = {0};
    int att[3] = {15, 15, 15};
    long knee_n = 0;
    const double gap = C_PSG_BYTE / CV_CLOCK;
    for (long i = 0; i < pcm.n; i++) {
        double x = gain * highpass(&h, pcm.x[i]);
        if (fabs(x) > 0.75 * dac_top / 2) knee_n++;
        x = knee(x, dac_top / 2) + dac_top / 2;
        int k = (int)lrint(x / dac_top * 511);
        int t = dac_table[k < 0 ? 0 : k > 511 ? 511 : k];
        int want[3] = {t >> 8, (t >> 4) & 15, t & 15};
        for (int w = 0; w < 3; w++) {
            att[w] = want[w];
            hold(&out, parked(att[0], att[1], att[2]), w < 2 ? gap : PCM_S - 2 * gap);
        }
    }
    double cost = PCM_N * (C_PSG + 3 * C_PSG_BYTE + C_RUN);
    printf("dac: %ld samples (%ld in the knee); %d a list, 3 PSG bytes each: %.0f T a list, %.0f%% of a list\n", pcm.n, knee_n, PCM_N,
           cost, 100 * cost / LIST_T);
}

// mix: at each list, the two loudest tones (a tone already one of them
// first on a tie) as the console's tones 0 and 1, their periods and
// attenuations as mdsnd.c makes them; the board's other four as samples
// through tone 2, parked
static void mix(double gain) {
    int two[2] = {-1, -1};
    chip_t cv;
    chip_init(&cv);
    for (int k = 0; k < 3; k++) chip_write(&cv, 0x9f | k << 5);
    chip_write(&cv, 0xc1); chip_write(&cv, 0x00);       // tone 2 parked
    double end = evs[n_evs - 1].t + 0.5, cv_t = 0, cv_level = 0, rest = 0;
    bins_t pcm = {.per = PCM_S};
    hp_t h = {0};
    long samples = 0, lists = 0, tone_bytes = 0;
    int att2 = 15;
    const double cstep = 16.0 / CV_CLOCK;
    while (board_t < end) {
        int mask[2] = {7, 7};
        for (int k = 0; k < 2; k++)
            if (two[k] >= 0) mask[two[k] / 3] &= ~(1 << two[k] % 3);
        double lv = board_step(mask);
        long before = pcm.n;
        hold(&pcm, lv, MD_STEP);
        if (pcm.n == before) continue;
        // a sample: tone 2's attenuation for it, the console run to its time
        double x = gain * highpass(&h, pcm.x[pcm.n - 1]);
        x = knee(x, 0.5 * vol[0] / 2) + 0.5 * vol[0] / 2;
        att2 = nearest_att(x);
        samples++;
        double t = (double)samples * PCM_S;
        while (cv_t + cstep <= t) {
            hold(&out, cv_level + rest, cstep);
            cv_t += cstep;
            cv_level = chip_step(&cv, 3);
        }
        rest = 0.5 * vol[att2];
        if (samples % PCM_N) continue;
        // a list: the two loudest tones
        int att[6], pick[2] = {-1, -1};
        for (int v = 0; v < 6; v++) att[v] = board[v / 3].volume[v % 3];
        for (int k = 0; k < 2; k++) {
            int best = -1;
            for (int v = 0; v < 6; v++) {
                if (att[v] == 15 || v == pick[0]) continue;
                int was = v == two[0] || v == two[1];
                if (best < 0 || att[v] < att[best] || (att[v] == att[best] && was && !(best == two[0] || best == two[1]))) best = v;
            }
            pick[k] = best;
        }
        // each keeps its channel if it had one
        if (pick[0] == two[1] || pick[1] == two[0]) { int s = pick[0]; pick[0] = pick[1]; pick[1] = s; }
        for (int k = 0; k < 2; k++) {
            two[k] = pick[k];
            int v = pick[k], a = v >= 0 ? att[v] : 15;
            int n = v >= 0 ? mdsnd_period((uint16_t)board[v / 3].period[v % 3]) : 1023;
            chip_write(&cv, 0x80 | k << 5 | (n & 15));
            chip_write(&cv, n >> 4);
            chip_write(&cv, 0x90 | k << 5 | mdsnd_att((uint8_t)a));
            tone_bytes += 3;
        }
        lists++;
    }
    double tb = (double)tone_bytes / (double)(lists ? lists : 1), cost = C_PSG + C_PSG_BYTE * tb + PCM_N * (C_PSG + C_PSG_BYTE + C_RUN);
    printf("mix: %ld lists: %.0f PSG bytes for the two tones, then %d samples of 1 byte: %.0f T a list, %.0f%% of a list\n", lists,
           tb, PCM_N, cost, 100 * cost / LIST_T);
}

// ---- the console's chip from the lists' PSG bytes ----
static void tones(const char *name) {
    FILE *f = fopen(name, "r");
    if (!f) { perror(name); exit(2); }
    chip_t cv;
    chip_init(&cv);
    const double step = 16.0 / CV_CLOCK;
    double t = 0, level = 0;
    char line[512];
    long lists = 0, bytes = 0;
    while (fgets(line, sizeof line, f)) {
        char *p = line;
        long l = strtol(p, &p, 10);
        double at = (double)l * LIST_S + (480 + 114) / CV_CLOCK;     // after the list's start and its register
        while (t + step <= at) { hold(&out, level, step); t += step; level = chip_step(&cv, 7); }
        int b, k = 0;
        while (sscanf(p, " %x%n", &b, &k) == 1) { chip_write(&cv, b); p += k; bytes++; }
        lists++;
    }
    fclose(f);
    double cost = C_PSG + C_PSG_BYTE * (double)bytes / (double)lists;
    printf("tones: %ld lists, %.1f PSG bytes a list: %.0f T a list, %.1f%% of a list\n", lists, (double)bytes / (double)lists, cost,
           100 * cost / LIST_T);
}

int main(int argc, char **argv) {
    if (argc < 4) { fprintf(stderr, "usage: sndsim board|tones|dac|mix IN OUT.wav [gain]\n"); return 2; }
    double v = 1.0 / 4;                 // MAME: a quarter of the range a channel, 2 dB a step
    for (int i = 0; i < 15; i++) { vol[i] = v; v /= 1.258925412; }
    vol[15] = 0;
    const char *mode = argv[1];
    double gain = argc > 4 ? atof(argv[4]) : 1.0;
    if (!strcmp(mode, "tones")) tones(argv[2]);
    else {
        read_psglog(argv[2]);
        if (!n_evs) { fprintf(stderr, "sndsim: no writes in %s\n", argv[2]); return 2; }
        if (!strcmp(mode, "board")) {
            static const int all[2] = {7, 7};
            double end = evs[n_evs - 1].t + 0.5;
            while (board_t < end) hold(&out, board_step(all), MD_STEP);
        } else if (!strcmp(mode, "dac")) dac(gain);
        else if (!strcmp(mode, "mix")) mix(gain);
        else { fprintf(stderr, "sndsim: no mode %s\n", mode); return 2; }
    }
    write_wav(argv[3]);
    return 0;
}
