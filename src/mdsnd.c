// mdsnd.c -- see mdsnd.h.
#include "mdsnd.h"

#include <string.h>

// The loudness. MAME mixes the board's two chips at half volume each and
// the console's one at full, so the board's attenuations as they are come
// out about 6 dB louder than the arcade game in MAME, and louder than a
// ColecoVision cartridge (MAME's -wavwrite, tools/wavlevel.py: cartridges
// -20.5 to -23.9 dBFS rms, about -22). MDSND_DOWN steps of 2 dB bring it
// down. The board's quiet end would then fall into silence, so from
// attenuation KNEE on the steps are halved: the board's last 2 x DOWN
// steps above silence take the DOWN that are left. At 3, the scripted
// game (test/mrdo/soundcmp.sh) comes to -22.0 dBFS rms through the real
// kernel in MAME (the arcade game -21.2, Coleco's own Mr. Do! cartridge
// -23.9), and KNEE is 8: the game's tones spend 99% of their time at
// attenuations 0 to 8, which keep their balance exactly. Only the quiet
// tails of a few notes (9 and on) fade a little faster, and no note is
// lost.
#define KNEE (14 - 2 * MDSND_DOWN)
static uint8_t att_table[16];
static uint8_t att_ready;

static void att_init(void) {
    for (int a = 0; a < 15; a++) {
        int v = a + MDSND_DOWN;
        if (a > KNEE) v = KNEE + MDSND_DOWN + ((a - KNEE) * (14 - KNEE - MDSND_DOWN) * 2 + (14 - KNEE)) / (2 * (14 - KNEE));
        att_table[a] = (uint8_t)(v > 14 ? 14 : v);
    }
    att_table[15] = 15;
    att_ready = 1;
}

uint8_t mdsnd_att(uint8_t a) {
    if (!att_ready) att_init();
    return att_table[a & 15];
}

// the console's clock is 3,579,545 Hz, the board's 4,100,000
uint16_t mdsnd_period(uint16_t p) {
    uint32_t n = ((uint32_t)p * 3579545u + 2050000u) / 4100000u;
    return (uint16_t)(n < 1 ? 1 : n > 1023 ? 1023 : n);
}

void mdsnd_init(mdsnd_t *s) {
    memset(s, 0, sizeof *s);
    s->voice[0] = s->voice[1] = s->voice[2] = -1;
    s->noise_ctrl = 0xff;
    s->period[0] = s->period[1] = s->period[2] = 1;
    if (!att_ready) att_init();
}

static int put_channel(uint8_t *o, int ch, uint16_t n, uint8_t att) {
    o[0] = (uint8_t)(0x80 | ch << 5 | (n & 15));
    o[1] = (uint8_t)((n >> 4) & 0x3f);
    o[2] = (uint8_t)(0x90 | ch << 5 | att);
    return 3;
}

int mdsnd_bytes(mdsnd_t *s, const md_psg_t psg[2], uint8_t *out) {
    uint8_t att[6];
    for (int v = 0; v < 6; v++) att[v] = psg[v / 3].reg[2 * (v % 3) + 1] & 15;
    // the noise: the louder of the two (the first on a tie)
    int nc = (psg[1].reg[7] & 15) < (psg[0].reg[7] & 15) ? 1 : 0;
    uint8_t natt = psg[nc].reg[7] & 15, nctrl = psg[nc].reg[6] & 7;
    int forced = natt < 15 && (nctrl & 3) == 3 ? nc * 3 + 2 : -1;      // the noise follows that tone's period: it goes in channel 2
    // the three loudest tones, those playing first on a tie
    bool keep[6] = {false};
    int chosen = 0, audible = 0;
    for (int v = 0; v < 6; v++) audible += att[v] < 15;
    if (forced >= 0) { keep[forced] = true; chosen++; }
    for (int level = 0; level < 15 && chosen < 3; level++) {
        for (int pass = 0; pass < 2 && chosen < 3; pass++)
            for (int v = 0; v < 6 && chosen < 3; v++) {
                if (keep[v] || att[v] != level) continue;
                bool playing = s->voice[0] == v || s->voice[1] == v || s->voice[2] == v;
                if (playing != (pass == 0)) continue;
                keep[v] = true;
                chosen++;
            }
    }
    int kept = 0;
    for (int v = 0; v < 6; v++) kept += keep[v] && att[v] < 15;
    if (kept < audible) s->dropped++;
    // the channels: a tone that plays keeps its own, the rest take those free
    int8_t next[3] = {-1, -1, -1};
    for (int c = 0; c < 3; c++)
        if (s->voice[c] >= 0 && keep[s->voice[c]]) next[c] = s->voice[c];
    if (forced >= 0 && next[2] != forced) {
        for (int c = 0; c < 2; c++)
            if (next[c] == forced) next[c] = -1;
        if (next[2] >= 0) {             // channel 2's tone moves to a free one
            for (int c = 0; c < 2; c++)
                if (next[c] < 0) { next[c] = next[2]; break; }
        }
        next[2] = (int8_t)forced;
    }
    for (int v = 0; v < 6; v++) {
        if (!keep[v] || next[0] == v || next[1] == v || next[2] == v) continue;
        for (int c = 0; c < 3; c++)
            if (next[c] < 0) { next[c] = (int8_t)v; break; }
    }
    int n = 0;
    for (int c = 0; c < 3; c++) {
        int v = next[c];
        s->voice[c] = (int8_t)v;
        if (v < 0) {
            n += put_channel(out + n, c, s->period[c], 15);
            continue;
        }
        s->period[c] = mdsnd_period(psg[v / 3].period[v % 3]);
        n += put_channel(out + n, c, s->period[c], mdsnd_att(att[v]));
    }
    if (natt < 15 && nctrl != s->noise_ctrl) {
        out[n++] = (uint8_t)(0xE0 | nctrl);
        s->noise_ctrl = nctrl;
    }
    out[n++] = (uint8_t)(0xF0 | mdsnd_att(natt));
    return n;
}

int mdsnd_quiet(mdsnd_t *s, uint8_t *out) {
    s->voice[0] = s->voice[1] = s->voice[2] = -1;
    out[0] = 0x9F; out[1] = 0xBF; out[2] = 0xDF; out[3] = 0xFF;
    return 4;
}
