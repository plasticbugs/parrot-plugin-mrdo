// cart_host.c -- the cart's side on the Mac: the board run a list at a time
// as the plugin runs it (src/mdrun.c), the controls through src/mdpad.h,
// the picture and sound through src/mdcv.c and src/mdsnd.c. For previews,
// the lists' numbers and the sound's tests. (Donkey Kong's.)
//
//   cart_host SETDIR [-lists N] [-script FILE] [-png DIR -at L,L,...]
//             [-stats FILE] [-tiles] [-clash] [-check] [-behind N]
//             [-fscript FILE [-dump FILE]] [-bin FILE] [-psg FILE] [-pens]
//
// -script: lines "LIST joy|key|pad|btn|fire HEX": from that list on, the
// console's joystick nibble (low = held), its keypad key (cvinput.h's: 0-9,
// a * and b #, ff none), a USB pad's directions (GP_UP ...) or buttons, the
// fire buttons (1: held). -png: at each list in -at, what the console
// shows (cv_LIST.png, 256 x 192 doubled), the picture before the TMS9918's
// limits (ideal_LIST.png), MAME's (mame_LIST.png, 192 x 240) and the two
// side by side (pair_LIST.png). -tiles: no TMS9918 sprites. -clash: every
// 10th list, the pixels the TMS9918's limits change. -check: after each
// picture, the tiles as mdcv scaled them against MAME's picture (the board
// drawn by md_render without its sprites, turned) scaled tile by tile.
// -behind N: every Nth list made as the plugin makes one when it's behind.
// -fscript: md_host's script instead (frames, the bits pressed; "d1"
// sets DSW1 as it reads, 0xdb the rack test, to see later rounds), each
// line's inputs set at that frame's VBLANK as md_host and MAME set them, so
// the game is MAME's frame for frame (the sound's tests). -dump: then each
// VBLANK's record as md_host -dump writes it, to check the board run a list
// at a time is the board run a frame at a time. -bin: the lists as
// test/host/host.c's lists.bin (tools/mame-replay.sh plays them). -psg:
// each list's PSG bytes, a line a list ("LIST b b ..."). -stats: a line a
// list (bytes, T, the bytes still to send, a hash of the list). All of
// these are made from the ROMs: keep them under $TMPDIR.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cvscale.h"
#include "md.h"
#include "mdcv.h"
#include "mdpad.h"
#include "mdrun.h"
#include "mdsnd.h"
#include "z80.h"

static uint8_t maincpu[0x8000], gfx1[0x2000], gfx2[0x2000], gfx3[0x2000], proms[0x60];

static void load(const char *dir, const char *name, uint8_t *dst, size_t size) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb");
    if (!f || fread(dst, 1, size, f) != size) { fprintf(stderr, "cart_host: can't read %s\n", path); exit(1); }
    fclose(f);
}

// ---- PNG, stored (no compression) ------------------------------------------------------
static uint32_t crc_table[256];

static uint32_t crc(uint32_t c, const uint8_t *p, size_t n) {
    if (!crc_table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            crc_table[i] = v;
        }
    c = ~c;
    while (n--) c = crc_table[(c ^ *p++) & 255] ^ (c >> 8);
    return ~c;
}

static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static void chunk(FILE *f, const char *type, const uint8_t *d, size_t n) {
    uint8_t h[8];
    be32(h, (uint32_t)n);
    memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f);
    fwrite(d, 1, n, f);
    uint32_t c = crc(crc(0, (const uint8_t *)type, 4), d, n);
    be32(h, c);
    fwrite(h, 1, 4, f);
}

static void png(const char *name, int w, int h, const uint8_t *rgb, int scale) {
    int W = w * scale, H = h * scale;
    size_t row = (size_t)W * 3 + 1, raw_n = row * H;
    uint8_t *raw = malloc(raw_n);
    for (int y = 0; y < H; y++) {
        raw[y * row] = 0;
        for (int x = 0; x < W; x++) memcpy(raw + y * row + 1 + x * 3, rgb + ((size_t)(y / scale) * w + x / scale) * 3, 3);
    }
    size_t blocks = (raw_n + 65534) / 65535, z_n = 2 + raw_n + blocks * 5 + 4;
    uint8_t *z = malloc(z_n), *p = z;
    *p++ = 0x78; *p++ = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    for (size_t off = 0; off < raw_n; off += 65535) {
        size_t n = raw_n - off < 65535 ? raw_n - off : 65535;
        *p++ = off + n == raw_n;
        *p++ = (uint8_t)n; *p++ = (uint8_t)(n >> 8); *p++ = (uint8_t)~n; *p++ = (uint8_t)(~n >> 8);
        memcpy(p, raw + off, n);
        p += n;
    }
    be32(p, b << 16 | a);
    p += 4;
    FILE *f = fopen(name, "wb");
    if (!f) { fprintf(stderr, "cart_host: can't write %s\n", name); exit(1); }
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    uint8_t ihdr[13];
    be32(ihdr, (uint32_t)W); be32(ihdr + 4, (uint32_t)H);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = ihdr[11] = ihdr[12] = 0;
    chunk(f, "IHDR", ihdr, 13);
    chunk(f, "IDAT", z, (size_t)(p - z));
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
}

static void cv_png(const char *name, const uint8_t *px) {
    static uint8_t rgb[MDCV_W * MDCV_H * 3];
    for (int i = 0; i < MDCV_W * MDCV_H; i++) {
        uint32_t c = mdcv_tms_rgb[px[i] & 15];
        rgb[i * 3] = (uint8_t)(c >> 16); rgb[i * 3 + 1] = (uint8_t)(c >> 8); rgb[i * 3 + 2] = (uint8_t)c;
    }
    png(name, MDCV_W, MDCV_H, rgb, 2);
}

// MAME's picture of the board the last picture was made from (mdrun's
// copy, put in the board's RAM for md_render and taken out again), turned
// (ROT270: display x = raw y - 32, display y = 247 - raw x), palette entries
static const mdcv_board_t *shown;
static uint8_t fb[MD_H][MD_W];
enum { DW = MD_H, DH = MD_W };          // MAME's picture turned: 192 x 240

static void mame_pens(uint8_t *out, bool sprites) {
    static mdcv_board_t live;
    mdcv_board(&live);
    if (shown) {
        memcpy(md_bgram, shown->bg, 0x800);
        memcpy(md_fgram, shown->fg, 0x800);
        memcpy(md_spriteram, shown->spr, 0x100);
        md_scrollx = shown->scrollx; md_scrolly = shown->scrolly; md_flip = shown->flip;
    }
    if (!sprites) memset(md_spriteram, 0, 0x100);
    md_render(fb);
    memcpy(md_bgram, live.bg, 0x800);
    memcpy(md_fgram, live.fg, 0x800);
    memcpy(md_spriteram, live.spr, 0x100);
    md_scrollx = live.scrollx; md_scrolly = live.scrolly; md_flip = live.flip;
    for (int dy = 0; dy < DH; dy++)
        for (int dx = 0; dx < DW; dx++) out[dy * DW + dx] = fb[dx][MD_W - 1 - dy];
}

static void mame_rgb(uint8_t *rgb) {
    static uint8_t pens[DW * DH];
    mame_pens(pens, true);
    for (int i = 0; i < DW * DH; i++) {
        uint32_t c = md_rgb[pens[i]];
        rgb[i * 3] = (uint8_t)(c >> 16); rgb[i * 3 + 1] = (uint8_t)(c >> 8); rgb[i * 3 + 2] = (uint8_t)c;
    }
}

// MAME's picture (192 x 240, its 3:4) and the console's (256 x 192 at the
// TV's 4:3: 240 high it is 320 wide), both doubled, on gray
static void pair_png(const char *name, const uint8_t *px) {
    enum { MW = 2 * DW, MH = 2 * DH, CW = 640, PW = MW + 16 + CW, PH = MH };
    static uint8_t m[DW * DH * 3], out[PW * PH * 3];
    mame_rgb(m);
    memset(out, 0x30, sizeof out);
    for (int y = 0; y < MH; y++)
        for (int x = 0; x < MW; x++) memcpy(out + (y * PW + x) * 3, m + ((y / 2) * DW + x / 2) * 3, 3);
    for (int y = 0; y < MH; y++)
        for (int x = 0; x < CW; x++) {
            uint32_t c = mdcv_tms_rgb[px[(y * MDCV_H / MH) * MDCV_W + x * MDCV_W / CW] & 15];
            uint8_t *o = out + (y * PW + MW + 16 + x) * 3;
            o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c;
        }
    png(name, PW, PH, out, 1);
}

// ---- the scaled tiles, checked -----------------------------------------------------------
// A tile (8 x 8 pens) to 7 x 7 as the cvscale rules make it: lines 3 and 4
// one (cvscale_mid, a line's ends their own neighbours' stand-ins), then
// columns 3 and 4 (cvscale_pick); a letter's tile (top and bottom lines and
// first column one color) loses its bottom line and first column. Written
// here again, from cvscale.h and README.md, to check mdcv.c's.
static void tile78(const uint8_t t[8][8], uint8_t o[7][7]) {
    bool glyph = true;                  // (top and bottom lines and first column one color: those go)
    for (int i = 0; i < 8; i++) glyph &= t[0][i] == t[0][0] && t[7][i] == t[0][0] && t[i][0] == t[0][0];
    if (glyph) {
        for (int v = 0; v < 7; v++)
            for (int u = 0; u < 7; u++) o[v][u] = t[v][u + 1];
        return;
    }
    uint8_t m[7][8];
    for (int k = 0; k < 3; k++) memcpy(m[k], t[k], 8);
    for (int x = 0; x < 8; x++) {
        int xb = x ? x - 1 : 1, xa = x < 7 ? x + 1 : 6;
        m[3][x] = cvscale_mid(t[3][x], t[4][x], t[2][x], t[5][x], t[3][xb], t[3][xa], t[4][xb], t[4][xa]);
    }
    for (int k = 5; k < 8; k++) memcpy(m[k - 1], t[k], 8);
    for (int r = 0; r < 7; r++) {
        o[r][0] = m[r][0]; o[r][1] = m[r][1]; o[r][2] = m[r][2];
        o[r][3] = cvscale_pick(m[r][3], m[r][4], m[r][2], m[r][5]);
        o[r][4] = m[r][5]; o[r][5] = m[r][6]; o[r][6] = m[r][7];
    }
}

static bool check_scaled(int l) {
    static uint8_t pens[DW * DH], want[MDCV_H][MDCV_W], got[MDCV_H][MDCV_W];
    mame_pens(pens, false);
    mdcv_scaled(&got[0][0]);
    memcpy(want, got, sizeof want);         // (the black between the pieces: as it is)
    for (int p = 0; p < mdcv_pieces(); p++) {
        int c0, r0, nc, nr, x, y;
        mdcv_layout(p, &c0, &r0, &nc, &nr, &x, &y);
        for (int r = 0; r < nr; r++)
            for (int c = 0; c < nc; c++) {
                uint8_t t[8][8], o[7][7];
                for (int v = 0; v < 8; v++)
                    for (int u = 0; u < 8; u++) t[v][u] = pens[((r0 + r) * 8 + v) * DW + (c0 + c) * 8 + u];
                tile78(t, o);
                for (int v = 0; v < 7; v++)
                    for (int u = 0; u < 7; u++) want[y + 7 * r + v][x + 7 * c + u] = mdcv_pen[o[v][u]];
            }
    }
    if (!memcmp(want, got, sizeof want)) return false;
    static int told;
    if (told++ < 3)
        for (int yy = 0; yy < MDCV_H; yy++)
            for (int xx = 0; xx < MDCV_W; xx++)
                if (want[yy][xx] != got[yy][xx]) {
                    printf("list %d: scaled tiles differ first at %d,%d (%d, not %d)\n", l, xx, yy, got[yy][xx], want[yy][xx]);
                    return true;
                }
    return true;
}

// ---- md_host's script, at the VBLANKs -------------------------------------------------------
static struct { int frame; char port[4]; int v; } fev[8192];
static int nfev;
static FILE *fdump;

static void fscript_hook(void) {
    if (fdump) {                        // md_host's record
        static uint8_t rec[8 + 0x1000 + 0x100 + 0x1000 + 32];
        uint8_t *p = rec;
        memcpy(p, "MDFR", 4); p += 4;
        uint32_t fn = md_frames;
        memcpy(p, &fn, 4); p += 4;
        memcpy(p, md_bgram, 0x800); p += 0x800;
        memcpy(p, md_fgram, 0x800); p += 0x800;
        memcpy(p, md_spriteram, 0x100); p += 0x100;
        memcpy(p, md_ram, 0x1000); p += 0x1000;
        z80_regs_t r;
        z80_regs(&r);
        uint16_t w[13] = {r.pc, r.sp, r.af, r.bc, r.de, r.hl, r.ix, r.iy, r.af2, r.bc2, r.de2, r.hl2, r.wz};
        memcpy(p, w, 26); p += 26;
        *p++ = r.r; *p++ = r.i; *p++ = r.im; *p++ = r.iff1; *p++ = r.iff2; *p++ = r.halt;
        fwrite(rec, 1, (size_t)(p - rec), fdump);
    }
    for (int i = 0; i < nfev; i++) {
        if (fev[i].frame != (int)md_frames) continue;
        if (!strcmp(fev[i].port, "p1")) md_in.p1 = (uint8_t)(~fev[i].v & 0x7f) | 0x80;
        if (!strcmp(fev[i].port, "p2")) md_in.p2 = (uint8_t)~fev[i].v;
        if (!strcmp(fev[i].port, "d1")) md_in.dsw1 = (uint8_t)fev[i].v;   // (DSW1 as it reads: 0xdb the rack test on)
    }
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: cart_host SETDIR [options]\n"); return 2; }
    const char *dir = argv[1], *script = NULL, *fscript = NULL, *pngdir = NULL, *at = "", *statsname = NULL;
    const char *binname = NULL, *psgname = NULL;
    int lists = 2400, behind_every = 0;
    bool clash = false, check = false, pens = false;
    uint64_t clash_px = 0, clash_pics = 0;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "-lists")) lists = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-script")) script = argv[++i];
        else if (!strcmp(argv[i], "-png")) pngdir = argv[++i];
        else if (!strcmp(argv[i], "-at")) at = argv[++i];
        else if (!strcmp(argv[i], "-stats")) statsname = argv[++i];
        else if (!strcmp(argv[i], "-tiles")) mdcv_sprites = false;
        else if (!strcmp(argv[i], "-clash")) clash = true;
        else if (!strcmp(argv[i], "-check")) check = true;
        else if (!strcmp(argv[i], "-pens")) pens = true;
        else if (!strcmp(argv[i], "-behind")) behind_every = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-fscript")) fscript = argv[++i];
        else if (!strcmp(argv[i], "-dump")) fdump = fopen(argv[++i], "wb");
        else if (!strcmp(argv[i], "-bin")) binname = argv[++i];
        else if (!strcmp(argv[i], "-psg")) psgname = argv[++i];
        else { fprintf(stderr, "cart_host: what is %s?\n", argv[i]); return 2; }
    }
    load(dir, "a4-01.bin", maincpu, 0x2000);
    load(dir, "c4-02.bin", maincpu + 0x2000, 0x2000);
    load(dir, "e4-03.bin", maincpu + 0x4000, 0x2000);
    load(dir, "f4-04.bin", maincpu + 0x6000, 0x2000);
    load(dir, "s8-09.bin", gfx1, 0x1000);
    load(dir, "u8-10.bin", gfx1 + 0x1000, 0x1000);
    load(dir, "r8-08.bin", gfx2, 0x1000);
    load(dir, "n8-07.bin", gfx2 + 0x1000, 0x1000);
    load(dir, "h5-05.bin", gfx3, 0x1000);
    load(dir, "k5-06.bin", gfx3 + 0x1000, 0x1000);
    load(dir, "u02--2.bin", proms, 0x20);
    load(dir, "t02--3.bin", proms + 0x20, 0x20);
    load(dir, "f10--1.bin", proms + 0x40, 0x20);
    static md_roms_t roms;
    roms = (md_roms_t){maincpu, gfx1, gfx2, gfx3, proms};
    static struct { int list; char what[8]; unsigned v; } ev[8192];
    int nev = 0;
    if (script) {
        FILE *f = fopen(script, "r");
        if (!f) { fprintf(stderr, "cart_host: can't read %s\n", script); return 1; }
        char line[256];
        while (fgets(line, sizeof line, f) && nev < 8192)
            if (sscanf(line, "%d %7s %x", &ev[nev].list, ev[nev].what, &ev[nev].v) == 3) nev++;
        fclose(f);
    }
    if (fscript) {
        FILE *f = fopen(fscript, "r");
        if (!f) { fprintf(stderr, "cart_host: can't read %s\n", fscript); return 1; }
        char line[256];
        while (fgets(line, sizeof line, f) && nfev < 8192)
            if (sscanf(line, "%d %3s %x", &fev[nfev].frame, fev[nfev].port, &fev[nfev].v) == 3) nfev++;
        fclose(f);
    }
    static mdcv_t cv;
    static mdrun_t run;
    static uint8_t list[MDCV_LIST_MAX];
    mdcv_init(&cv);
    md_init(&roms);
    md_in.p1 = md_in.p2 = 0xff;
    mdcv_prepare();
    if (fscript) md_on_vblank = fscript_hook;
    mdrun_start(&run, &cv);
    mdpad_t pad = {0};
    uint8_t joy = 0x0F, fire = 3;
    int key = MDKEY_NONE;
    uint32_t pad_dirs = 0, pad_buttons = 0;
    FILE *stats = statsname ? fopen(statsname, "w") : NULL;
    FILE *bin = binname ? fopen(binname, "wb") : NULL, *psg = psgname ? fopen(psgname, "w") : NULL;
    uint64_t bytes = 0;
    uint32_t most = 0, backlog_lists = 0, backlog_most = 0, check_bad = 0, check_partial = 0;
    static uint8_t px[MDCV_W * MDCV_H];
    for (int l = 1; l <= lists; l++) {
        for (int i = 0; i < nev; i++) {
            if (ev[i].list != l) continue;
            if (!strcmp(ev[i].what, "joy")) joy = (uint8_t)ev[i].v;
            if (!strcmp(ev[i].what, "key")) key = ev[i].v == 0xff ? MDKEY_NONE : (int)ev[i].v;
            if (!strcmp(ev[i].what, "pad")) pad_dirs = ev[i].v;
            if (!strcmp(ev[i].what, "btn")) pad_buttons = ev[i].v;
            if (!strcmp(ev[i].what, "fire")) fire = ev[i].v ? 2 : 3;
        }
        if (!fscript) mdpad_frame(&pad, joy, fire, key, pad_dirs, pad_buttons, &md_in.p1, &md_in.p2);
        uint32_t pics = run.pictures;
        run.behind = behind_every > 0 && l % behind_every == 0;
        size_t n = mdrun_list(&run, list);
        shown = run.shown;
        if (check && run.pictures != pics) {    // (pictures that left tiles for the next aren't whole)
            uint32_t left = 0;
            for (int r = 0; r < MDCV_ROWS; r++) left |= cv.pending[r];
            if (left) check_partial++;
            else check_bad += check_scaled(l);
        }
        bytes += n;
        if (n > most) most = (uint32_t)n;
        uint32_t left = mdcv_backlog(&cv);
        if (left) backlog_lists++;
        if (left > backlog_most) backlog_most = left;
        if (stats) {
            uint32_t h = 2166136261u;
            for (size_t i = 0; i < n; i++) h = (h ^ list[i]) * 16777619u;
            fprintf(stats, "%d %zu %u %u %08x\n", l, n, cv.stats.t_max, left, h);
        }
        if (bin) {
            uint32_t ms = (uint32_t)((uint64_t)l * MDCV_LIST_T * 1000u / 3579545u);
            uint8_t h[9] = {'F', 0, (uint8_t)(l & 15), (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)ms, (uint8_t)(ms >> 8), (uint8_t)(ms >> 16), 0};
            fwrite(h, 1, 9, bin);
            fwrite(list, 1, n, bin);
        }
        if (psg) {
            fprintf(psg, "%d", l);
            for (int k = 0; k < cv.tone_n; k++) fprintf(psg, " %02X", cv.tone_bytes[k]);
            fprintf(psg, "\n");
        }
        if (clash && l % 10 == 0) {
            static uint8_t a[MDCV_W * MDCV_H];
            mdcv_ideal(a);
            mdcv_screen(&cv, px);
            for (int i = 0; i < MDCV_W * MDCV_H; i++) clash_px += a[i] != px[i];
            clash_pics++;
        }
        char want[16];
        snprintf(want, sizeof want, "%d", l);
        const char *p = at;
        while (pngdir && *p) {
            size_t len = strcspn(p, ",");
            if (len == strlen(want) && !strncmp(p, want, len)) {
                char name[1100];
                static uint8_t rgb[DW * DH * 3];
                mdcv_screen(&cv, px);
                snprintf(name, sizeof name, "%s/cv_%05d.png", pngdir, l);
                cv_png(name, px);
                snprintf(name, sizeof name, "%s/pair_%05d.png", pngdir, l);
                pair_png(name, px);
                mdcv_ideal(px);
                snprintf(name, sizeof name, "%s/ideal_%05d.png", pngdir, l);
                cv_png(name, px);
                mame_rgb(rgb);
                snprintf(name, sizeof name, "%s/mame_%05d.png", pngdir, l);
                png(name, DW, DH, rgb, 1);
            }
            p += len + (p[len] == ',');
        }
    }
    if (pens) {
        bool seen[256] = {false};
        for (int i = 0; i < 256; i++) {
            if (seen[i]) continue;
            printf("pen %3d %06X -> %d\n", i, md_rgb[i], mdcv_pen[i]);
            for (int j = i; j < 256; j++)
                if (md_rgb[j] == md_rgb[i]) seen[j] = true;
        }
    }
    if (stats) fclose(stats);
    if (fdump) fclose(fdump);
    if (bin) fclose(bin);
    if (psg) fclose(psg);
    printf("lists %d: %.0f bytes on average, %u at most; longest list %u T (a list is %d); %u lists ended with bytes still to send (%u at most)\n",
           lists, (double)bytes / lists, most, cv.stats.t_max, MDCV_LIST_T, backlog_lists, backlog_most);
    printf("pictures %u (%u rested), tiles %u (%u pictures left some), cells %u, pattern bytes %u, color bytes %u, sprite bytes %u, "
           "refreshed %u; TMS9918 sprites %u (%u refused for room); lists with a tone left out %u\n",
           run.pictures, run.rested, cv.stats.tiles, cv.stats.deferred, cv.stats.cells, cv.stats.pat_bytes, cv.stats.col_bytes,
           cv.stats.spr_bytes, cv.stats.refreshed, cv.stats.hw, cv.stats.hw_refused, run.snd.dropped);
    if (check) printf("check: %u of %u pictures' scaled tiles weren't the board's (%u partial, not checked)\n", check_bad, run.pictures, check_partial);
    if (behind_every) printf("behind every %d lists: %u pictures cut short by it\n", behind_every, run.hurried);
    if (clash) printf("clash: %.1f pixels a picture differ from the picture before the TMS9918's limits\n", (double)clash_px / (double)(clash_pics ? clash_pics : 1));
    return 0;
}
