// mdcv.c -- see mdcv.h. The lists, the colors, the sprites' handling and
// the 8 x 1 spans are the Donkey Kong plugin's (dkcv.c, from Pac-Man's
// and Q*bert's); the layers, the 7/8 scale and the layout are new.
#include "mdcv.h"

#include <math.h>
#include <string.h>

#include "cvscale.h"

// ---- lists (from gbkernel.asm's costs) -----------------------------------------------
#define FRAME_T    (262 * 228)
#define VBLANK_T   (70 * 228)
#define C_START    480
#define C_RUN_VB   106
#define C_BYTE_VB  23
#define C_RUN_ACT  106
#define C_BYTE_ACT 31
#define C_PSG      75
#define C_PSG_BYTE 52
#define C_REG      114
#define C_END_VB   54
#define C_END      52
#define VB_LIMIT   (VBLANK_T - 2000)
#define LIST_LIMIT (FRAME_T - 4000)

#define PATTERNS 0x0000
#define COLORS   0x2000
#define NAMES    0x1800
#define SAT      0x1B00
#define SPAT     0x3800
#define BLACK    1

typedef struct {
    uint8_t *b;
    size_t n;
    uint32_t t;
    bool vblank;
} list_t;

static void l_run_head(list_t *l, uint16_t addr, int n) {
    l->t += l->vblank ? C_RUN_VB + n * C_BYTE_VB : C_RUN_ACT + n * C_BYTE_ACT;
    l->b[l->n++] = 1;
    l->b[l->n++] = (uint8_t)addr;
    l->b[l->n++] = (uint8_t)((addr >> 8) & 0x3F) | 0x40;
    l->b[l->n++] = (uint8_t)n;
}

static void l_psg(list_t *l, const uint8_t *d, int n) {
    l->t += C_PSG + C_PSG_BYTE * n;
    l->b[l->n++] = 2;
    l->b[l->n++] = (uint8_t)n;
    memcpy(l->b + l->n, d, n);
    l->n += n;
}

static void l_reg(list_t *l, uint8_t r, uint8_t v) {
    l->t += C_REG;
    l->b[l->n++] = 3;
    l->b[l->n++] = v;
    l->b[l->n++] = 0x80 | r;
}

static void l_end_vblank(list_t *l) {
    if (!l->vblank) return;
    l->vblank = false;
    l->t += C_END_VB;
    l->b[l->n++] = 0;
}

static int room(const list_t *l) {
    int t = l->vblank ? ((int)VB_LIMIT - (int)l->t - C_END_VB - C_RUN_VB) / C_BYTE_VB
                      : ((int)LIST_LIMIT - (int)l->t - C_END - C_RUN_ACT) / C_BYTE_ACT;
    return t > 255 ? 255 : t;
}

// ---- colors -----------------------------------------------------------------------
const uint32_t mdcv_tms_rgb[16] = {0x000000, 0x000000, 0x21C842, 0x5EDC78, 0x5455ED, 0x7D76FC, 0xD4524D, 0x42EBF5,
                                   0xFC5554, 0xFF7978, 0xD4C154, 0xE6CE80, 0x21B03B, 0xC95BBA, 0xCCCCCC, 0xFFFFFF};

static float tms_lab[16][3];
static uint16_t nearer[16][16];         // [c][a] bit b: c is nearer a than b
#define NEARER(c, a, b) ((nearer[c][a] >> (b)) & 1)
static bool colors_ready;

static void oklab(uint32_t rgb, float *out) {
    float c[3];
    for (int i = 0; i < 3; i++) {
        float v = (float)((rgb >> (16 - 8 * i)) & 255) / 255.0f;
        c[i] = v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
    }
    float l = cbrtf(0.4122214708f * c[0] + 0.5363325363f * c[1] + 0.0514459929f * c[2]);
    float m = cbrtf(0.2119034982f * c[0] + 0.6806995451f * c[1] + 0.1073969566f * c[2]);
    float s = cbrtf(0.0883024619f * c[0] + 0.2817188376f * c[1] + 0.6299787005f * c[2]);
    out[0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
    out[1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    out[2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

static float d2(const float *a, const float *b) {
    float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
    return x * x + y * y + z * z;
}

static void colors_init(void) {
    for (int i = 1; i < 16; i++) oklab(mdcv_tms_rgb[i], tms_lab[i]);
    for (int c = 1; c < 16; c++)
        for (int a = 1; a < 16; a++)
            for (int b = 1; b < 16; b++)
                if (d2(tms_lab[c], tms_lab[a]) <= d2(tms_lab[c], tms_lab[b])) nearer[c][a] |= (uint16_t)(1u << b);
    colors_ready = true;
}

// The board's colors (md_rgb: the PROMs through MAME's resistor weights)
// as TMS9918 colors: the nearest in OKLab, but for those the game's
// characters would lose themselves in (pen_fix, from the previews: see
// README.md)
uint8_t mdcv_pen[256];
uint8_t mdcv_spen[64];                  // a sprite's: color * 4 + pen (1-3)
static bool pens_ready;

static uint8_t nearest(uint32_t rgb) {
    float lab[3];
    oklab(rgb, lab);
    uint8_t best = 1;
    float bd2 = 1e9f;
    for (int t = 1; t < 16; t++) {
        float d = d2(lab, tms_lab[t]);
        if (d < bd2) { bd2 = d; best = (uint8_t)t; }
    }
    return best;
}

// sprite pens as another TMS9918 color than the nearest: the sprite
// color, the pen, the TMS9918 color
typedef struct { uint8_t color, pen, tms; } pen_fix_t;
static const pen_fix_t pen_fix[] = {
    {5, 3, 10},                         // the apples' lime bottom (C0FF00, nearest light green, lost on the green dirt): yellow
};

// and the tiles': a color everywhere (0xRRGGBB), or one tile color's pen
// (the dirt's colors: rounds a different look each, the cherries and
// apples clear of them)
static const struct { uint32_t rgb; uint8_t tms; } tile_fix[] = {
    {0x585858, 14},                     // dark gray (the EXTRA letters not yet won; nearest dark red): gray
};
static const pen_fix_t dirt_fix[] = {
    {0x28, 3, 10},                      // round 1's maroon (580000; nearest black, the tunnels' own): dark yellow
                                        // (dark red, the nearer, hides the cherries' and apples' red)
    {0x33, 1, 7},                       // round 2's aqua (00FFB4; nearest light green, round 1's): cyan
    {0x23, 1, 7},                       // round 10's (58FFB4), the same
    {0x07, 1, 7},                       // round 3's teal (3CC0B4; light green and cyan as near): cyan
    {0x3e, 0, 10},                      // round 7's brown (B45800; dark red, the cherries' and apples' red): dark yellow
    {0x34, 1, 10},                      // round 30's brown (B45800) and red (E50000) both dark red: the brown dark yellow
};

static void pens_init(void) {
    for (int i = 0; i < 256; i++) {
        uint32_t rgb = md_rgb[i];
        mdcv_pen[i] = rgb ? nearest(rgb) : BLACK;
        for (size_t k = 0; k < sizeof tile_fix / sizeof tile_fix[0]; k++)
            if (rgb == tile_fix[k].rgb) mdcv_pen[i] = tile_fix[k].tms;
    }
    for (size_t k = 0; k < sizeof dirt_fix / sizeof dirt_fix[0]; k++)
        mdcv_pen[dirt_fix[k].color * 4 + dirt_fix[k].pen] = dirt_fix[k].tms;
    for (int i = 0; i < 64; i++) mdcv_spen[i] = mdcv_pen[md_sprite_color[i]];
    for (size_t k = 0; k < sizeof pen_fix / sizeof pen_fix[0]; k++)
        mdcv_spen[pen_fix[k].color * 4 + pen_fix[k].pen] = pen_fix[k].tms;
    pens_ready = true;
}

// ---- the layout ------------------------------------------------------------------
// MAME's picture, turned (192 x 240, 24 x 30 tiles), in pieces of tiles,
// each scaled by 7/8 to its place on the TMS9918's screen. The playfield
// (rows 2 to 27, 168 x 182) in the middle, from x 48 (an 8-pixel place's
// edge, so its edge shares no place with the margin's black); in the 48
// pixels left of it the scores, TOP and the lives (two to a row), in the
// 40 right of it the EXTRA box stood on end (draw_panel) and the scene. A
// score is 6 digits, 42 pixels.
typedef struct { uint8_t c0, r0, nc, nr; uint8_t x, y; } piece_t;
#define PF_X   48
#define PF_Y   5
#define PF_TOP 2                        // the playfield's first row
#define PF_W   (24 * 7)
#define PF_H   (26 * 7)
#define LEFT   3                        // a 6-digit score in the left margin
#define LABEL  13                       // a 3-letter label over it
#define RIGHT  218                      // a 5-letter piece in the right margin
static const piece_t layout[] = {
    {0, 2, 24, 26, PF_X, PF_Y},         // the playfield
    {3, 0, 3, 1, LABEL, 8},             // "1ST"
    {1, 1, 6, 1, LEFT, 16},             // its score
    {19, 0, 3, 1, LABEL, 32},           // "2ND"
    {17, 1, 6, 1, LEFT, 40},            // its score
    {13, 29, 3, 1, LABEL, 56},          // "TOP"
    {17, 29, 6, 1, LEFT, 64},           // the high score
    {0, 28, 4, 2, 10, 84},              // the lives, 2 to a row
    {4, 28, 4, 2, 10, 100},
    {8, 28, 4, 2, 10, 116},
    {13, 28, 5, 1, RIGHT, 92},          // "SCENE"
    {18, 28, 5, 1, RIGHT, 100},         // "....1"
    {7, 0, 10, 2, 0, 0},                // the EXTRA box: the panel (draw_panel), the last piece
};
#define PIECES (int)(sizeof layout / sizeof layout[0])
#define PANEL (PIECES - 1)

// The EXTRA box (MAME's rows 0 and 1, columns 7 to 16: 80 x 16) is too wide
// for a margin, so it stands on end in the right one: its five letters (8
// x 6 each, 12 apart from x 13, on lines 5 to 10) one under the other, at
// their own size, in a box drawn in the box's own color. Sprites over the
// box (the letter the alpha monsters carry, lit) go with their letter.
#define PANEL_X 227
#define PANEL_Y 8
#define PANEL_W 18                      // border 2, 3 apart, a letter 8, 3, border 2
#define PANEL_H (2 + 3 + 5 * 9 - 3 + 3 + 2)
#define LETTER_X0 13                    // the first letter in the box
#define LETTER_DX 12
#define LETTER_Y0 5
#define LETTER_W 8
#define LETTER_H 6

static int8_t tile_piece[MDCV_ROWS][MDCV_COLS];     // the piece each of MAME's tiles is in (-1: none)

// Each of the board's sprites, turned and scaled by itself (16 x 16 to 14
// x 14), kept while its code, color and flips stay the same (the cache,
// below), and those on the screen in a picture (vis)
typedef struct {
    uint32_t key;                       // what it was made from (0: nothing)
    uint8_t n, col[3];                  // its colors (TMS9918): its pens', 3 at most
    uint16_t at[3][14];                 // where each is: bit c of row r
} scaled_t;

typedef struct {
    uint8_t e;                          // the entry (sprite RAM / 4)
    bool mrdo;                          // Mr. Do himself
    int16_t x, y;                       // its 14 x 14's top left on the TMS9918's screen
    int16_t x0, y0, x1, y1;             // that, clipped to its piece
    const scaled_t *img;
    uint16_t top[14];                   // where it shows: bit c of row r, column c (in its place, a pen, none after it with one there)
    uint16_t hw_m;                      // its colors in TMS9918 sprites (bit c: color c)
    uint8_t hw_n, hw_c[2];              // them, as a count and colors
} vis_t;

// The picture's state, kept from one to the next: the room the plugin has
// before the game (mdcv_scratch: a message's canvas, the card's reads), and
// made as new at the first picture. Each part is described where it's used.
static union {
    struct {
        uint8_t small[MDCV_H][MDCV_W / 2];
        scaled_t cache[MDCV_ENTRIES];
        vis_t vis[MDCV_ENTRIES];
        uint32_t ov_hash[24][32];
        uint16_t hw_pat[32][16];
        uint8_t sband[8][MDCV_W];
    } p;
    uint8_t room[52 * 1024];
    uint64_t align;                     // (the plugin keeps the card's state in it)
} pic_u;

// the picture scaled and laid out, as TMS9918 colors, two pixels a byte (x
// even in the low half)
#define small pic_u.p.small
#define SMALL(y, x) ((small[y][(x) >> 1] >> (((x) & 1) * 4)) & 15)

static bool layout_ready, small_clear;

static void layout_init(void) {
    memset(tile_piece, -1, sizeof tile_piece);
    for (int p = 0; p < PIECES; p++)
        for (int r = layout[p].r0; r < layout[p].r0 + layout[p].nr; r++)
            for (int c = layout[p].c0; c < layout[p].c0 + layout[p].nc; c++) tile_piece[r][c] = (int8_t)p;
    layout_ready = true;
}

uint8_t *mdcv_scratch(size_t *n) {
    *n = sizeof pic_u.room;
    small_clear = false;
    return pic_u.room;
}

// ---- the 8 x 8 places to make again ----------------------------------------------------
static uint32_t cells[24];              // a bit a column, a word a band

static void mark(int x0, int y0, int x1, int y1) {     // pixels x0..x1 - 1, y0..y1 - 1
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > MDCV_W) x1 = MDCV_W;
    if (y1 > MDCV_H) y1 = MDCV_H;
    if (x0 >= x1 || y0 >= y1) return;
    uint32_t m = (x1 + 7) / 8 >= 32 ? ~0u : (1u << ((x1 + 7) / 8)) - 1;
    m &= ~((1u << (x0 / 8)) - 1);
    for (int b = y0 / 8; b <= (y1 - 1) / 8; b++) cells[b] |= m;
}

// ---- the tiles: the two layers, as mrdo_v.cpp draws them ------------------------------
static const mdcv_board_t *bd;          // the board the picture is made from
static uint8_t fg_solid[512 / 8];       // a front tile with no pen 0 (the back never shows through it)
static uint8_t bg_blank[512 / 8];       // a back tile all pen 0 (nothing of it shows, unless forced opaque)

// The screen's tile at column dc, row dr (turned): the front layer's tile
// (dc + 4) * 32 + 30 - dr, its row v the tile's row v (md.h); the back
// layer's pixels from where its scroll puts them, up to two tiles across
// and two down. Its hash: what it is made of.
static inline int fg_index(int dc, int dr) { return (dc + 4) * 32 + 30 - dr; }

static uint32_t tile_key(int dc, int dr) {
    int i = fg_index(dc, dr);
    uint8_t attr = bd->fg[i], code = bd->fg[0x400 + i];
    uint32_t h = 2166136261u;
    h = (h ^ attr) * 16777619u;
    h = (h ^ code) * 16777619u;
    int full = ((attr & 0x80) << 1) | code;
    if ((attr & 0x40) || (fg_solid[full >> 3] >> (full & 7) & 1)) return h;     // the back doesn't show
    int sx0 = 240 - 8 * dr, sy0 = 8 * dc + 32;  // the raw screen's x (240 - 8 dr .. 247 - 8 dr) and y
    int bx0 = (sx0 + bd->scrollx) & 255, by0 = (sy0 + bd->scrolly) & 255;
    int ncx = (bx0 & 7) ? 2 : 1, ncy = (by0 & 7) ? 2 : 1;
    uint32_t hb = 2166136261u;
    bool shows = false;                 // (back tiles that show nothing don't count, nor where they are)
    for (int a = 0; a < ncx; a++)
        for (int b = 0; b < ncy; b++) {
            int t = (((by0 >> 3) + b) & 31) * 32 + (((bx0 >> 3) + a) & 31);
            uint8_t at = bd->bg[t];
            int code = bd->bg[0x400 + t] + ((at & 0x80) << 1);
            uint32_t id = (at & 0x40) || !(bg_blank[code >> 3] >> (code & 7) & 1) ? (uint32_t)at << 8 | bd->bg[0x400 + t] : 0;
            shows |= id != 0;
            hb = (hb ^ id) * 16777619u;
            hb = (hb ^ (id >> 8)) * 16777619u;
        }
    if (!shows) return h;
    h = (h ^ (uint32_t)((bx0 & 7) << 4 | (by0 & 7))) * 16777619u;
    return (h ^ hb) * 16777619u;
}

// the tile's 8 x 8 palette entries (row v, pixel u), the front over the back
static void compose(int dc, int dr, uint8_t out[8][8]) {
    int i = fg_index(dc, dr);
    uint8_t fattr = bd->fg[i];
    int fcode = bd->fg[0x400 + i] + ((fattr & 0x80) << 1);
    uint8_t fcol = (uint8_t)((fattr & 0x3f) * 4);
    bool fforce = fattr & 0x40;
    int sy0 = 8 * dc + 32;
    int by0 = (sy0 + bd->scrolly) & 255, s = by0 & 7;
    for (int v = 0; v < 8; v++) {
        unsigned frow = md_fg_rows[fcode][v];
        int sx = 247 - 8 * dr - v;
        int bx = (sx + bd->scrollx) & 255, vv = 7 - (bx & 7), tc = bx >> 3;
        int ta = (by0 >> 3) * 32 + tc, tb = (((by0 >> 3) + 1) & 31) * 32 + tc;
        uint8_t aa = bd->bg[ta], ab = bd->bg[tb];
        unsigned ra = md_bg_rows[bd->bg[0x400 + ta] + ((aa & 0x80) << 1)][vv];
        unsigned rb = md_bg_rows[bd->bg[0x400 + tb] + ((ab & 0x80) << 1)][vv];
        for (int u = 0; u < 8; u++) {
            int fp = (frow >> (2 * u)) & 3;
            uint8_t px;
            if (fp || fforce) px = (uint8_t)(fcol + fp);
            else {
                int y = s + u;
                uint8_t at = y < 8 ? aa : ab;
                int bp = y < 8 ? (ra >> (2 * y)) & 3 : (rb >> (2 * (y - 8))) & 3;
                px = bp || (at & 0x40) ? (uint8_t)((at & 0x3f) * 4 + bp) : 0;
            }
            out[v][u] = px;
        }
    }
}

// n x n pens (n 8 or 16) to 7n/8: of each 8 lines the 4th and 5th made
// one (cvscale_mid, the line's ends their own neighbours' stand-ins), then
// the same for each 8 columns (cvscale_pick)
static void scale78(const uint8_t *in, int n, uint8_t *out) {
    uint8_t m[14][16];
    int mo = 0;
    for (int y = 0; y < n; y += 8) {
        const uint8_t *l = in + y * n;
        for (int k = 0; k < 3; k++) memcpy(m[mo++], l + k * n, (size_t)n);
        const uint8_t *u = l + 3 * n, *w = l + 4 * n, *b = l + 2 * n, *a = l + 5 * n;
        for (int x = 0; x < n; x++) {
            uint8_t ub = x ? u[x - 1] : u[x + 1], ua = x + 1 < n ? u[x + 1] : u[x - 1];
            uint8_t vb = x ? w[x - 1] : w[x + 1], va = x + 1 < n ? w[x + 1] : w[x - 1];
            m[mo][x] = cvscale_mid(u[x], w[x], b[x], a[x], ub, ua, vb, va);
        }
        mo++;
        for (int k = 5; k < 8; k++) memcpy(m[mo++], l + k * n, (size_t)n);
    }
    int w7 = n / 8 * 7;
    for (int r = 0; r < mo; r++) {
        uint8_t *o = out + r * w7;
        const uint8_t *s = m[r];
        for (int x = 0; x < n; x += 8, o += 7) {
            o[0] = s[x]; o[1] = s[x + 1]; o[2] = s[x + 2];
            o[3] = cvscale_pick(s[x + 3], s[x + 4], s[x + 2], s[x + 5]);
            o[4] = s[x + 5]; o[5] = s[x + 6]; o[6] = s[x + 7];
        }
    }
}

// the screen's tile at (dc, dr) made again, into its piece's place
// A tile whose top and bottom lines and first column are all one color
// (the font's letters and digits, 7 x 6 in the tile's lower right) loses
// its bottom line and first column instead, so the letters keep every line
// (a 5 merged in the middle reads as a 6). The rest are made by scale78.
static bool glyph78(const uint8_t px[8][8], uint8_t sc[7][7]) {
    uint8_t b = px[0][0];
    for (int i = 0; i < 8; i++)
        if (px[0][i] != b || px[7][i] != b || px[i][0] != b) return false;
    for (int v = 0; v < 7; v++) memcpy(sc[v], &px[v][1], 7);
    return true;
}

static void draw_tile(int dc, int dr) {
    const piece_t *pc = &layout[tile_piece[dr][dc]];
    uint8_t px[8][8], sc[7][7];
    compose(dc, dr, px);
    if (!glyph78(px, sc)) scale78(&px[0][0], 8, &sc[0][0]);
    int x0 = pc->x + 7 * (dc - pc->c0), y0 = pc->y + 7 * (dr - pc->r0);
    for (int v = 0; v < 7; v++) {
        uint8_t *d = small[y0 + v];
        for (int u = 0; u < 7; u++) {
            int x = x0 + u;
            uint8_t c = mdcv_pen[sc[v][u]];
            d[x >> 1] = (x & 1) ? (uint8_t)((d[x >> 1] & 0x0F) | c << 4) : (uint8_t)((d[x >> 1] & 0xF0) | c);
        }
    }
    mark(x0, y0, x0 + 7, y0 + 7);
}

// the sprites over the EXTRA box (their middles in it), as a hash: the panel
// is drawn again when it changes
static bool in_panel(const uint8_t *s, int *X0, int *Y0);
static uint32_t panel_sprites(void) {
    uint32_t h = 2166136261u;
    for (int e = MDCV_ENTRIES - 1; e >= 0; e--) {
        const uint8_t *s = &bd->spr[4 * e];
        int X0, Y0;
        if (!in_panel(s, &X0, &Y0)) continue;
        for (int k = 0; k < 4; k++) h = (h ^ s[k]) * 16777619u;
        h = (h ^ (uint32_t)e) * 16777619u;
    }
    return h;
}

static void entry_image(const uint8_t *s, uint8_t img[16][16], int *X0, int *Y0);

static void put_px(int x, int y, uint8_t c) {
    uint8_t *d = &small[y][x >> 1];
    *d = (x & 1) ? (uint8_t)((*d & 0x0F) | c << 4) : (uint8_t)((*d & 0xF0) | c);
}

// the EXTRA box on end (PANEL_X, PANEL_Y): the box's 20 tiles and the
// sprites over it as MAME draws them, then its border and each letter
static void draw_panel(void) {
    uint8_t box[16][80];
    for (int r = 0; r < 2; r++)
        for (int c = 0; c < 10; c++) {
            uint8_t px[8][8];
            compose(7 + c, r, px);
            for (int v = 0; v < 8; v++)
                for (int u = 0; u < 8; u++) box[r * 8 + v][c * 8 + u] = mdcv_pen[px[v][u]];
        }
    for (int e = MDCV_ENTRIES - 1; e >= 0; e--) {      // (entry 0 drawn last: in front)
        const uint8_t *s = &bd->spr[4 * e];
        int X0, Y0;
        if (!in_panel(s, &X0, &Y0)) continue;
        uint8_t img[16][16];
        entry_image(s, img, &X0, &Y0);
        for (int v = 0; v < 16; v++)
            for (int u = 0; u < 16; u++) {
                int bx = X0 + u - 56, by = Y0 + v;
                if (img[v][u] && bx >= 0 && bx < 80 && by >= 0 && by < 16) box[by][bx] = mdcv_spen[img[v][u]];
            }
    }
    uint8_t border = box[0][6];         // (the left border's, column 7's pen 1: black while the box is off)
    for (int y = 0; y < PANEL_H; y++)
        for (int x = 0; x < PANEL_W; x++) {
            bool edge = x < 2 || x >= PANEL_W - 2 || y < 2 || y >= PANEL_H - 2;
            put_px(PANEL_X + x, PANEL_Y + y, edge ? border : BLACK);
        }
    for (int i = 0; i < 5; i++)
        for (int y = 0; y < LETTER_H; y++)
            for (int x = 0; x < LETTER_W; x++)
                put_px(PANEL_X + 5 + x, PANEL_Y + 5 + 9 * i + y, box[LETTER_Y0 + y][LETTER_X0 + LETTER_DX * i + x]);
    mark(PANEL_X, PANEL_Y, PANEL_X + PANEL_W, PANEL_Y + PANEL_H);
}

// ---- the sprites ------------------------------------------------------------------------
#define cache pic_u.p.cache
#define vis pic_u.p.vis
static int nvis;
#define ov_hash pic_u.p.ov_hash         // a hash of each 8 x 8 of the sprites over the tiles, as the last picture left it

// Which sprite shows at a pixel is the last in vis whose 14 x 14 has a pen
// there (0 is see-through), in its place. That isn't kept as a picture:
// each sprite's pixels that show are worked out (top) from those after it
// that it meets, and the 8 x 8 places from them when they're needed.
static void tops(void) {
    for (int k = 0; k < nvis; k++) {    // less those after it (theirs not yet taken from)
        vis_t *v = &vis[k];
        for (int j = k + 1; j < nvis; j++) {
            const vis_t *w = &vis[j];
            int dx = w->x - v->x, dy = w->y - v->y;
            if (dx <= -14 || dx >= 14 || dy <= -14 || dy >= 14) continue;
            for (int r = dy > 0 ? dy : 0; r < 14 && r - dy < 14; r++) {
                uint32_t o = w->top[r - dy];
                v->top[r] &= (uint16_t)~(dx >= 0 ? o << dx : o >> -dx);
            }
        }
    }
}
// The sprites over band b's lines, painted in sband[] (only in the places
// marked in `at`, a bit a column, each cleared first): each pixel the
// color of the sprite that shows there (0x10 too: a TMS9918 sprite shows
// it), 0 none
#define sband pic_u.p.sband
MDCV_HOT static void paint_band(int b, uint32_t at) {
    for (uint32_t m = at; m; m &= m - 1) {
        int cx = __builtin_ctz(m);
        for (int k = 0; k < 8; k++) memset(&sband[k][cx * 8], 0, 8);
    }
    int cy0 = b * 8;
    for (int q = 0; q < nvis; q++) {
        const vis_t *v = &vis[q];
        if (v->y0 >= cy0 + 8 || cy0 >= v->y1) continue;
        int y0 = v->y0 > cy0 ? v->y0 : cy0, y1 = v->y1 < cy0 + 8 ? v->y1 : cy0 + 8;
        const scaled_t *im = v->img;
        uint8_t out[3];
        for (int i = 0; i < im->n; i++) out[i] = (uint8_t)(im->col[i] | ((v->hw_m >> im->col[i]) & 1) << 4);
        for (int y = y0; y < y1; y++) {
            uint32_t t = v->top[y - v->y];
            if (!t) continue;
            uint8_t *row = &sband[y - cy0][v->x];        // (its pixels that show are in its piece, x >= 0)
            for (int i = 0; i < im->n; i++)
                for (uint32_t m = t & im->at[i][y - v->y]; m; m &= m - 1) row[__builtin_ctz(m)] = out[i];
        }
    }
}

bool mdcv_sprites = true;

static int fdiv8(int a) { return a >= 0 ? a / 8 : -((-a + 7) / 8); }

// Where MAME's draw_sprites puts sprite RAM's entry: raw x s[3], y 256 -
// s[1], 16 x 16; turned, its top left at (y - 32, 232 - x) and its pixel
// (u, v) the gfx's line u (flipped: 15 - u), column 15 - v (flipped: v)
static void entry_image(const uint8_t *s, uint8_t img[16][16], int *X0, int *Y0) {
    int code = s[0] & 0x7f, color = s[2] & 0x0f;
    bool flipx = s[2] & 0x10, flipy = s[2] & 0x20;
    *X0 = 256 - s[1] - 32;
    *Y0 = 232 - s[3];
    if (!img) return;
    for (int v = 0; v < 16; v++) {
        uint32_t row = md_sprite_rows[code][flipx ? 15 - v : v];
        for (int u = 0; u < 16; u++) {
            int pen = (row >> (2 * (flipy ? 15 - u : u))) & 3;
            img[v][u] = pen ? (uint8_t)(color * 4 + pen) : 0;
        }
    }
}

static bool in_panel(const uint8_t *s, int *X0, int *Y0) {
    if (!s[1]) return false;
    entry_image(s, NULL, X0, Y0);
    int cx = *X0 + 8, cy = *Y0 + 8;
    return cx >= 0 && cx < 192 && cy >= 0 && cy < 240 && tile_piece[cy >> 3][cx >> 3] == PANEL;
}

// the board's sprites as the picture's: where each is (in the piece its
// middle is in), scaled, clipped to that piece
static void find_sprites(void) {
    nvis = 0;
    for (int e = MDCV_ENTRIES - 1; e >= 0; e--) {      // (entry 0 drawn last: in front)
        const uint8_t *s = &bd->spr[4 * e];
        if (!s[1]) continue;
        int X0, Y0;
        entry_image(s, NULL, &X0, &Y0);
        int cx = X0 + 8, cy = Y0 + 8;
        if (cx < 0 || cx >= 192 || cy < 0 || cy >= 240) continue;
        int p = tile_piece[cy >> 3][cx >> 3];
        if (p < 0 || p == PANEL) continue;     // (the panel's are drawn with it)
        const piece_t *pc = &layout[p];
        vis_t *v = &vis[nvis];
        v->e = (uint8_t)e;
        v->mrdo = p == 0 && (s[0] & 0x7f) < MDCV_MRDO_CODES;
        v->x = (int16_t)(pc->x + fdiv8(7 * (X0 - 8 * pc->c0) + 4));
        v->y = (int16_t)(pc->y + fdiv8(7 * (Y0 - 8 * pc->r0) + 4));
        int px0 = pc->x, py0 = pc->y, px1 = pc->x + 7 * pc->nc, py1 = pc->y + 7 * pc->nr;
        v->x0 = v->x < px0 ? (int16_t)px0 : v->x;
        v->y0 = v->y < py0 ? (int16_t)py0 : v->y;
        v->x1 = v->x + 14 > px1 ? (int16_t)px1 : (int16_t)(v->x + 14);
        v->y1 = v->y + 14 > py1 ? (int16_t)py1 : (int16_t)(v->y + 14);
        if (v->x0 >= v->x1 || v->y0 >= v->y1) continue;
        uint32_t key = 1u << 24 | (uint32_t)(s[2] & 0x3f) << 8 | (s[0] & 0x7f);
        scaled_t *c = &cache[e];
        if (c->key != key) {
            uint8_t img[16][16], sc[14][14];
            entry_image(s, img, &X0, &Y0);
            scale78(&img[0][0], 16, &sc[0][0]);
            memset(c->at, 0, sizeof c->at);
            c->n = 0;
            for (int r = 0; r < 14; r++)
                for (int u = 0; u < 14; u++) {
                    if (!sc[r][u]) continue;
                    uint8_t col = mdcv_spen[sc[r][u]];
                    int q = 0;
                    while (q < c->n && c->col[q] != col) q++;
                    if (q == c->n) {
                        if (q == 3) continue;       // (can't be: a sprite has 3 pens)
                        c->col[c->n++] = col;
                    }
                    c->at[q][r] |= (uint16_t)(1u << u);
                }
            c->key = key;
        }
        // its pens in its place (top: less those after it, in tops())
        uint16_t cols = (uint16_t)(((1u << (v->x1 - v->x)) - 1) & ~((1u << (v->x0 - v->x)) - 1));
        uint16_t any = 0;
        for (int r = 0; r < 14; r++) {
            int y = v->y + r;
            v->top[r] = y >= v->y0 && y < v->y1 ? (c->at[0][r] | c->at[1][r] | c->at[2][r]) & cols : 0;
            any |= v->top[r];
        }
        if (!any) continue;
        v->img = c;
        v->hw_n = 0;
        v->hw_m = 0;
        nvis++;
    }
}

// ---- the picture -------------------------------------------------------------------
// 8 pixels (TMS9918 colors; 0: the sprite covers it, any color will do,
// with `under` the color it would show) as a pattern byte and a color
// byte, the color byte kept as the console has it where it will do
static inline __attribute__((always_inline)) void span(mdcv_t *e, unsigned a, const uint8_t *c, const uint8_t *under) {
    uint8_t vc = e->vram_col[a], vp = e->vram_pat[a];
    uint8_t c0 = c[0];
    if (c0 && c[1] == c0 && c[2] == c0 && c[3] == c0 && c[4] == c0 && c[5] == c0 && c[6] == c0 && c[7] == c0) {
        uint8_t vf = vc >> 4, vb = vc & 15;
        if (vf == c0 || vb == c0) {
            e->want_col[a] = vc;
            e->want_pat[a] = vf == vb ? vp : vf == c0 ? 0xFF : 0x00;
        } else {
            e->want_col[a] = (uint8_t)(c0 << 4 | c0);
            e->want_pat[a] = vp;
        }
        return;
    }
    if (c0) {                           // two colors, all shown (the general case's answer)
        uint8_t d = 0;
        unsigned m0 = 0;
        int i = 0;
        for (; i < 8; i++) {
            uint8_t x = c[i];
            if (x == c0) m0 |= 0x80u >> i;
            else if (!x || (d && x != d)) break;
            else d = x;
        }
        if (i == 8) {
            static const uint8_t pop4[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};
            int n0 = pop4[m0 & 15] + pop4[m0 >> 4];
            uint8_t a1 = n0 > 4 ? c0 : n0 < 4 ? d : (c0 < d ? c0 : d), a2 = a1 == c0 ? d : c0;
            uint8_t vf = vc >> 4, vb = vc & 15, fg, bg;
            if (vf == a1 && vb == a2) { fg = a1; bg = a2; }
            else { fg = a2; bg = a1; }
            e->want_pat[a] = (uint8_t)(fg == c0 ? m0 : ~m0 & 0xFF);
            e->want_col[a] = (uint8_t)(fg << 4 | bg);
            return;
        }
    }
    uint8_t cnt[16] = {0};
    int shown = 0;
    for (int i = 0; i < 8; i++)
        if (c[i]) cnt[c[i]]++, shown++;
    if (!shown) {                       // all covered: as it is, if the console has it so
        if (vc) { e->want_pat[a] = vp; e->want_col[a] = vc; return; }
        c = under;
        for (int i = 0; i < 8; i++) cnt[c[i]]++;
    }
    // the two most used (ties: the lower color), the second 0 if one
    uint8_t a1 = 0, a2 = 0;
    for (int k = 1; k < 16; k++)
        if (cnt[k] > cnt[a1] || (!a1 && cnt[k])) a1 = (uint8_t)k;
    for (int k = 1; k < 16; k++)
        if (k != a1 && cnt[k] && (!a2 || cnt[k] > cnt[a2])) a2 = (uint8_t)k;
    uint8_t fg, bg;
    uint8_t vf = vc >> 4, vb = vc & 15;
    if (!a2) {                          // one color
        if (vf == a1 || vb == a1) { fg = vf; bg = vb; }
        else { fg = a1; bg = a1; }
    } else if (vf == a1 && vb == a2) { fg = a1; bg = a2; }
    else if (vf == a2 && vb == a1) { fg = a2; bg = a1; }
    else { fg = a2; bg = a1; }
    uint8_t pat = 0;
    for (int i = 0; i < 8; i++) {
        uint8_t x = c[i];
        bool on;
        if (!x) {                       // covered: the console's bit, if it shows what's under well enough
            uint8_t u = under[i];
            bool keep = (vp >> (7 - i)) & 1;
            uint8_t kc = keep ? fg : bg;
            if (kc == u || fg == bg) on = keep;
            else on = u == fg || (u != bg && NEARER(u, fg, bg));
        } else {
            on = x == fg || (x != bg && fg != bg && NEARER(x, fg, bg));
            if (fg == bg) on = (vp >> (7 - i)) & 1;
        }
        pat = (uint8_t)(pat << 1 | on);
    }
    e->want_pat[a] = pat;
    e->want_col[a] = (uint8_t)(fg << 4 | bg);
}

// an 8 x 8 place with sprites in it (band b painted), made again
MDCV_HOT static void make_over(mdcv_t *e, int b, int cx) {
    uint8_t c[8], u[8];
    e->bands |= 1u << b;
    for (int k = 0; k < 8; k++) {
        int y = b * 8 + k;
        for (int i = 0; i < 8; i++) {
            int x = cx * 8 + i;
            uint8_t bgc = SMALL(y, x), o = sband[k][x];
            u[i] = bgc;
            c[i] = !o ? bgc : (o & 0x10) ? 0 : o & 15;
        }
        span(e, (unsigned)(b * 256 + cx * 8 + k), c, u);
        e->stats.cells++;
    }
}

// the 8 x 8 places still marked in cells[] (none with sprites: those are
// made as they're looked at, in place_sprites), made again
MDCV_HOT static void make_cells(mdcv_t *e) {
    uint8_t c[8];
    for (int b = 0; b < 24; b++) {
        if (!cells[b]) continue;
        e->bands |= 1u << b;
        for (uint32_t m = cells[b]; m; m &= m - 1) {
            int cx = __builtin_ctz(m);
            for (int k = 0; k < 8; k++) {
                const uint8_t *row = &small[b * 8 + k][cx * 4];
                for (int i = 0; i < 4; i++) {
                    c[2 * i] = row[i] & 15;
                    c[2 * i + 1] = row[i] >> 4;
                }
                span(e, (unsigned)(b * 256 + cx * 8 + k), c, c);
            }
            e->stats.cells += 8;
        }
        cells[b] = 0;
    }
}

// n bytes the same (n a multiple of 4; newlib's memcmp goes a byte at a time)
static inline bool same(const void *a, const void *b, size_t n) {
    const uint8_t *p = a, *q = b;
    for (size_t i = 0; i < n; i += 4) {
        uint32_t x, y;
        memcpy(&x, p + i, 4);
        memcpy(&y, q + i, 4);
        if (x != y) return false;
    }
    return true;
}

// ---- the sprites' tables ---------------------------------------------------------------
// The patterns go in slots the console's attributes don't use, so a
// sprite never shows a pattern half sent; the attributes go after them.
static int pattern_slot(mdcv_t *e, const uint8_t *p, uint64_t used) {
    for (int s = 0; s < 64; s++)
        if (!(used >> s & 1) && same(e->want_spat[s], p, 32)) return s;
    uint64_t busy = used;
    for (int k = 0; k < 32 && e->vram_sat[4 * k] != 0xD0; k++) busy |= 1ull << (e->vram_sat[4 * k + 2] >> 2);
    for (int k = 0; k < 32 && e->want_sat[4 * k] != 0xD0; k++) busy |= 1ull << (e->want_sat[4 * k + 2] >> 2);
    static uint8_t next;
    for (int t = 0; t < 64; t++) {
        int s = (next + t) & 63;
        if (busy >> s & 1) continue;
        next = (uint8_t)(s + 1);
        memcpy(e->want_spat[s], p, 32);
        if (!same(e->want_spat[s], e->vram_spat[s], 32)) e->spat_dirty |= 1ull << s;
        else e->spat_dirty &= ~(1ull << s);
        return s;
    }
    return 0;
}

// the TMS9918 sprites: a moving sprite's main color (Mr. Do's two most
// used) where its lines have room, none ever a 5th on a line
#define hw_pat pic_u.p.hw_pat           // their pixels (bit 15 - x of row y)
static uint8_t hw_of[32], hw_col[32];   // whose (vis index) and their color
static int nhw;

#define MOVING 16                       // pictures a sprite counts as moving after it last moved

static bool give_hw(mdcv_t *e, int k, uint8_t *line_n, bool two) {
    vis_t *v = &vis[k];
    unsigned cnt[16] = {0};
    for (int q = 0; q < v->img->n; q++)
        for (int r = 0; r < 14; r++) cnt[v->img->col[q]] += (unsigned)__builtin_popcount(v->top[r] & v->img->at[q][r]);
    uint8_t a = 0, b = 0;
    for (int c = 1; c < 16; c++)
        if (cnt[c] > cnt[a]) a = (uint8_t)c;
    for (int c = 1; c < 16; c++)
        if (c != a && cnt[c] > cnt[b]) b = (uint8_t)c;
    if (!cnt[a]) return false;
    int need = two && cnt[b] >= 4 ? 2 : 1;
    if (nhw + need > 32) { e->stats.hw_refused++; return false; }
    int l0 = v->y < 0 ? 0 : v->y, l1 = v->y + 16 > MDCV_H ? MDCV_H : v->y + 16;
    for (int l = l0; l < l1; l++)
        if (line_n[l] + need > 4) { e->stats.hw_refused++; return false; }
    for (int l = l0; l < l1; l++) line_n[l] = (uint8_t)(line_n[l] + need);
    v->hw_n = (uint8_t)need;
    v->hw_c[0] = a;
    v->hw_c[1] = b;
    v->hw_m = (uint16_t)(1u << a | (need > 1 ? 1u << b : 0));
    for (int j = 0; j < need; j++) {
        hw_of[nhw] = (uint8_t)k;
        hw_col[nhw] = j ? b : a;
        nhw++;
    }
    e->stats.hw += (uint32_t)need;
    return true;
}

static void place_sprites(mdcv_t *e, uint32_t *now) {
    // the places they are in
    memset(now, 0, 24 * sizeof *now);
    for (int k = 0; k < nvis; k++) {
        const vis_t *v = &vis[k];
        uint32_t m = (1u << ((v->x1 - 1) / 8 + 1)) - 1;
        if ((v->x1 - 1) / 8 >= 31) m = ~0u;
        m &= ~((1u << (v->x0 / 8)) - 1);
        for (int b = v->y0 / 8; b <= (v->y1 - 1) / 8; b++) now[b] |= m;
    }
    // the TMS9918's sprites: Mr. Do; the moving ones (moved in the last
    // MOVING pictures: the monsters step every few frames), those that had
    // one first; then those standing still (the apples), where lines still
    // have room
    nhw = 0;
    uint8_t still[MDCV_ENTRIES];
    for (int k = 0; k < nvis; k++) {
        int en = vis[k].e;
        bool moved = vis[k].x != e->ex[en] || vis[k].y != e->ey[en];
        still[k] = moved ? 0 : e->still[en] < 255 ? (uint8_t)(e->still[en] + 1) : 255;
    }
    if (mdcv_sprites) {
        uint8_t line_n[MDCV_H] = {0};
        bool tried[MDCV_ENTRIES] = {false};
        for (int pass = 0; pass < 5; pass++)
            for (int k = nvis - 1; k >= 0; k--) {
                int en = vis[k].e;
                if (tried[k]) continue;
                bool moving = still[k] < MOVING;
                bool want = pass == 0 ? vis[k].mrdo
                          : pass == 1 ? moving && e->hw[en]
                          : pass == 2 ? moving
                          : pass == 3 ? e->hw[en]
                          : true;
                if (!want) continue;
                tried[k] = true;
                give_hw(e, k, line_n, vis[k].mrdo);
            }
    }
    memset(hw_pat, 0, sizeof hw_pat);
    for (int j = 0; j < nhw; j++) {
        const vis_t *v = &vis[hw_of[j]];
        for (int q = 0; q < v->img->n; q++) {
            if (v->img->col[q] != hw_col[j]) continue;
            for (int r = 0; r < 14; r++)
                for (uint32_t m = v->top[r] & v->img->at[q][r]; m; m &= m - 1)
                    hw_pat[j][r] |= (uint16_t)(0x8000 >> __builtin_ctz(m));
        }
    }
    // the places that differ from the last picture's (or whose tiles
    // changed): those with sprites made again now, those the sprites have
    // left marked for make_cells
    for (int b = 0; b < 24; b++) {
        uint32_t m = now[b] | e->cells_prev[b];
        if (!m) continue;
        if (now[b]) paint_band(b, now[b]);
        static const uint8_t none[8];
        for (; m; m &= m - 1) {
            int cx = __builtin_ctz(m);
            uint32_t h = 2166136261u;
            bool over = now[b] >> cx & 1;
            for (int k = 0; k < 8; k++) {
                const uint8_t *o = over ? &sband[k][cx * 8] : none;
                uint32_t w0, w1;
                memcpy(&w0, o, 4);
                memcpy(&w1, o + 4, 4);
                h = (h ^ w0) * 16777619u;
                h = (h ^ w1) * 16777619u;
            }
            if (h != ov_hash[b][cx]) {
                ov_hash[b][cx] = h;
                cells[b] |= 1u << cx;
            }
            if (over && (cells[b] >> cx & 1)) {
                make_over(e, b, cx);
                cells[b] &= ~(1u << cx);
            }
        }
    }
    for (int en = 0; en < MDCV_ENTRIES; en++) {
        e->ex[en] = e->ey[en] = -32768;
        e->hw[en] = false;
        e->still[en] = 0;
    }
    for (int k = 0; k < nvis; k++) {
        e->ex[vis[k].e] = vis[k].x;
        e->ey[vis[k].e] = vis[k].y;
        e->hw[vis[k].e] = vis[k].hw_n != 0;
        e->still[vis[k].e] = still[k];
    }
}

// the attributes: the front one first (vis's last is in front)
static void make_sprites(mdcv_t *e) {
    uint8_t sat[128];
    memset(sat, 0, sizeof sat);
    uint64_t used = 0;
    int n = 0;
    for (int j = nhw - 1; j >= 0; j--) {
        const vis_t *v = &vis[hw_of[j]];
        uint8_t p[32];
        for (int y = 0; y < 16; y++) {
            p[y] = (uint8_t)(hw_pat[j][y] >> 8);        // left half: 0-15
            p[16 + y] = (uint8_t)hw_pat[j][y];          // right half: 16-31
        }
        int s = pattern_slot(e, p, used);
        used |= 1ull << s;
        int y = v->y - 1;
        sat[4 * n] = (uint8_t)(y < -32 ? 0xE0 : y & 0xFF);
        if (sat[4 * n] == 0xD0) sat[4 * n] = 0xD1;
        sat[4 * n + 1] = (uint8_t)v->x;
        sat[4 * n + 2] = (uint8_t)(s << 2);
        sat[4 * n + 3] = hw_col[j];
        n++;
    }
    sat[4 * n] = 0xD0;
    memcpy(e->want_sat, sat, (size_t)(4 * n + 1));
}

void mdcv_board(mdcv_board_t *b) {
    memcpy(b->bg, md_bgram, sizeof b->bg);
    memcpy(b->fg, md_fgram, sizeof b->fg);
    memcpy(b->spr, md_spriteram, sizeof b->spr);
    b->scrollx = md_scrollx;
    b->scrolly = md_scrolly;
    b->flip = md_flip;
}

MDCV_HOT bool mdcv_picture(mdcv_t *e, const mdcv_board_t *b) {
    bd = b;
    if (!colors_ready) colors_init();
    if (!pens_ready) mdcv_prepare();
    if (!layout_ready) layout_init();
    if (!small_clear) {                 // (the plugin's room before the game)
        memset(small, BLACK * 0x11, sizeof small);
        memset(cache, 0, sizeof cache);
        memset(ov_hash, 0xff, sizeof ov_hash);
        small_clear = true;
        e->pic_valid = false;
    }
    // the tiles that changed (all of them after a message), row by row,
    // and those an earlier picture left
    uint32_t changed[MDCV_ROWS];
    memcpy(changed, e->pending, sizeof changed);
    for (int r = 0; r < MDCV_ROWS; r++)
        for (int c = 0; c < MDCV_COLS; c++) {
            if (tile_piece[r][c] < 0) continue;
            uint32_t k = tile_key(c, r);
            if (e->pic_valid && k == e->key_seen[r][c]) continue;
            e->key_seen[r][c] = k;
            changed[r] |= 1u << c;
        }
    // drawn from row_next on, up to MDCV_TILES (or tiles_most); the rows
    // past that wait
    int done = 0, r0 = e->row_next, most = e->tiles_most ? e->tiles_most : MDCV_TILES;
    bool full = false, panel = !e->pic_valid;
    for (int k = 0; k < MDCV_ROWS; k++) {
        int r = (r0 + k) % MDCV_ROWS;
        e->pending[r] = 0;
        if (!changed[r]) continue;
        int n = __builtin_popcount(changed[r]);
        if (!full && done && done + n > most) {
            full = true;
            e->row_next = (uint8_t)r;
            e->stats.deferred++;
        }
        if (full) {
            e->pending[r] = changed[r];
            continue;
        }
        done += n;
        for (uint32_t m = changed[r]; m; m &= m - 1) {
            int c = __builtin_ctz(m);
            if (tile_piece[r][c] == PANEL) panel = true;
            else draw_tile(c, r);
        }
    }
    uint32_t pk = panel_sprites();
    if (panel || pk != e->panel_key) {
        e->panel_key = pk;
        draw_panel();
    }
    e->stats.tiles += (uint32_t)done;
    if (!e->pic_valid) {                // the black between the pieces too
        for (int i = 0; i < 24; i++) cells[i] = ~0u;
        e->pic_valid = true;
    }
    uint32_t now[24];
    find_sprites();
    tops();
    place_sprites(e, now);
    memcpy(e->cells_prev, now, sizeof now);
    make_cells(e);
    make_sprites(e);
    e->stats.pictures++;
    e->dirty = true;
    return !full;
}

void mdcv_canvas(mdcv_t *e, const uint8_t *px) {
    if (!colors_ready) colors_init();
    if (!layout_ready) layout_init();
    e->pic_valid = false;
    uint8_t c[8];
    for (int y = 0; y < MDCV_H; y++)
        for (int cx = 0; cx < 32; cx++) {
            for (int i = 0; i < 8; i++) {
                uint8_t v = px[y * MDCV_W + cx * 8 + i];
                c[i] = v ? v : BLACK;
            }
            span(e, (unsigned)((y >> 3) * 256 + cx * 8 + (y & 7)), c, c);
        }
    e->bands = ~0u;
    e->want_sat[0] = 0xD0;              // no sprites
    memset(e->cells_prev, 0xff, sizeof e->cells_prev);
    memset(e->hw, 0, sizeof e->hw);
    memset(ov_hash, 0xff, sizeof ov_hash);
    memset(e->pending, 0, sizeof e->pending);
    small_clear = false;                // (the canvas may be the plugin's room)
    e->stats.pictures++;
    e->dirty = true;
}

static void screen_of(const uint8_t *pat, const uint8_t *colt, const uint8_t *sat, const uint8_t (*spat)[32], uint8_t *px) {
    for (int y = 0; y < MDCV_H; y++)
        for (int x = 0; x < MDCV_W; x++) {
            unsigned a = (unsigned)(((y >> 3) * 32 + (x >> 3)) * 8 + (y & 7));
            uint8_t c = colt[a];
            c = (pat[a] & (0x80 >> (x & 7))) ? c >> 4 : c & 15;
            px[y * MDCV_W + x] = c ? c : BLACK;
        }
    // the sprites, the TMS9918's way: 4 a line at most, the first in front
    uint8_t seen[MDCV_H] = {0};
    for (int k = 0; k < 32 && sat[4 * k] != 0xD0; k++) {
        int y0 = sat[4 * k] >= 0xE0 ? (int)sat[4 * k] - 256 + 1 : sat[4 * k] + 1;
        int x0 = sat[4 * k + 1], s = sat[4 * k + 2] >> 2;
        uint8_t col = sat[4 * k + 3] & 15;
        for (int v = 0; v < 16; v++) {
            int y = y0 + v;
            if (y < 0 || y >= MDCV_H || seen[y] >= 4) continue;
            seen[y]++;
            uint16_t w = (uint16_t)(spat[s][v] << 8 | spat[s][16 + v]);
            for (int u = 0; u < 16; u++) {
                int x = x0 + u;
                if (x < MDCV_W && col && (w & (0x8000 >> u)) && !(px[y * MDCV_W + x] & 0x80))
                    px[y * MDCV_W + x] = col | 0x80;    // (the front sprite's pixel stays)
            }
        }
    }
    for (int i = 0; i < MDCV_W * MDCV_H; i++) px[i] &= 15;
}

void mdcv_screen(const mdcv_t *e, uint8_t *px) {
    screen_of(e->vram_pat, e->vram_col, e->vram_sat, (const uint8_t (*)[32])e->vram_spat, px);
}

void mdcv_layout(int i, int *c0, int *r0, int *nc, int *nr, int *x, int *y) {
    if (!layout_ready) layout_init();
    const piece_t *p = &layout[i];
    *c0 = p->c0, *r0 = p->r0, *nc = p->nc, *nr = p->nr, *x = p->x, *y = p->y;
}
int mdcv_pieces(void) { return PANEL; }    // (the tiles' pieces: the panel isn't scaled)

void mdcv_scaled(uint8_t *px) {
    for (int y = 0; y < MDCV_H; y++)
        for (int x = 0; x < MDCV_W; x++) px[y * MDCV_W + x] = SMALL(y, x);
}

void mdcv_ideal(uint8_t *px) {
    for (int b = 0; b < 24; b++) {
        paint_band(b, ~0u);
        for (int cx = 0; cx < 32; cx++) {
            for (int k = 0; k < 8; k++)
                for (int i = 0; i < 8; i++) {
                    int y = b * 8 + k, x = cx * 8 + i;
                    uint8_t o = sband[k][x];
                    px[y * MDCV_W + x] = o ? o & 15 : SMALL(y, x);
                }
        }
    }
}

// ---- what the console needs ----------------------------------------------------------
static inline bool need_pat(const mdcv_t *e, unsigned j) { return e->want_pat[j] != e->vram_pat[j]; }
static inline bool need_col(const mdcv_t *e, unsigned j) { return e->want_col[j] != e->vram_col[j]; }

// The next bytes to send, from the cursor on
MDCV_HOT static bool next_run(mdcv_t *e, bool *color, unsigned *s, int *m, unsigned most) {
    if (!e->dirty) return false;
    unsigned i = e->cursor;
    int band = -1;
    for (unsigned k = 0; k < MDCV_BYTES;) {
        if (!(i & 255)) {
            if (band >= 0) e->bands &= ~(1u << band);
            band = -1;
            if (k + 256 <= MDCV_BYTES && !(e->bands >> (i >> 8) & 1)) {
                k += 256;
                i = i + 256 == MDCV_BYTES ? 0 : i + 256;
                continue;
            }
            band = (int)(i >> 8);
        }
        if (!(i & 3) && k + 4 <= MDCV_BYTES) {
            uint32_t w, v, wc, vc;
            memcpy(&w, e->want_pat + i, 4);
            memcpy(&v, e->vram_pat + i, 4);
            memcpy(&wc, e->want_col + i, 4);
            memcpy(&vc, e->vram_col + i, 4);
            if (w == v && wc == vc) {
                k += 4;
                i = i + 4 == MDCV_BYTES ? 0 : i + 4;
                continue;
            }
        }
        bool nc = need_col(e, i);
        if (!nc && !need_pat(e, i)) {
            k++;
            i = i + 1 == MDCV_BYTES ? 0 : i + 1;
            continue;
        }
        e->cursor = (uint16_t)i;
        *color = nc;
        *s = i;
        unsigned end = i + 1, gap = 0;
        for (unsigned j = i + 1; j < MDCV_BYTES && j - i < most; j++) {
            if (nc ? need_col(e, j) : need_pat(e, j)) { end = j + 1; gap = 0; }
            else if (++gap > 3) break;
        }
        *m = (int)(end - i);
        return true;
    }
    e->dirty = false;
    return false;
}

static void put_run(mdcv_t *e, list_t *l, bool color, unsigned s, int n) {
    l_run_head(l, (uint16_t)((color ? COLORS : PATTERNS) + s), n);
    uint8_t *d = l->b + l->n;
    if (color) {
        memcpy(d, e->want_col + s, n);
        memcpy(e->vram_col + s, d, n);
        e->stats.col_bytes += (unsigned)n;
    } else {
        memcpy(d, e->want_pat + s, n);
        memcpy(e->vram_pat + s, d, n);
        e->stats.pat_bytes += (unsigned)n;
    }
    l->n += n;
    e->stats.runs++;
}

// The sprites' bytes go before the picture's, a run at a time: the
// patterns first (into slots no attribute points at, so none shows half
// sent), then the attributes, from the end back, a sprite's 4 bytes in one
// run. From the end back, a longer table is in place before the old end
// mark goes, and a shorter one's end mark goes first.
static int sat_len(const uint8_t *sat) {
    int n = 0;
    while (n < 32 && sat[4 * n] != 0xD0) n++;
    return n < 32 ? 4 * n + 1 : 128;
}

// one run of at most `most` bytes; false if none was sent
static bool sprite_piece(mdcv_t *e, list_t *l, int most) {
    while (e->spat_dirty) {
        int s = __builtin_ctzll(e->spat_dirty);
        const uint8_t *w = e->want_spat[s];
        uint8_t *v = e->vram_spat[s];
        int j = 0, end = 32;
        while (j < 32 && w[j] == v[j]) j++;
        while (end > j && w[end - 1] == v[end - 1]) end--;
        if (j == 32) { e->spat_dirty &= ~(1ull << s); continue; }
        int n = end - j < most ? end - j : most;
        if (n < 1) return false;
        l_run_head(l, (uint16_t)(SPAT + 32 * s + j), n);
        memcpy(l->b + l->n, w + j, n);
        memcpy(v + j, w + j, n);
        l->n += n;
        e->stats.spr_bytes += (unsigned)n;
        if (same(w, v, 32)) e->spat_dirty &= ~(1ull << s);
        return true;
    }
    int len = sat_len(e->want_sat), d = len - 1;
    while (d >= 0 && e->want_sat[d] == e->vram_sat[d]) d--;
    if (d < 0) return false;
    int s = d / 4 * 4;
    if (d - s + 1 > most) return false;
    while (s >= 4 && d - (s - 4) + 1 <= most && memcmp(e->want_sat + s - 4, e->vram_sat + s - 4, 4)) s -= 4;
    int n = d - s + 1;
    l_run_head(l, (uint16_t)(SAT + s), n);
    memcpy(l->b + l->n, e->want_sat + s, n);
    memcpy(e->vram_sat + s, e->want_sat + s, n);
    l->n += n;
    e->stats.spr_bytes += (unsigned)n;
    return true;
}

// what's on screen written again as it is (a byte the console misread is
// put right within a few seconds)
static void refresh_run(mdcv_t *e, list_t *l, int n) {
    unsigned at = e->refresh_at;
    bool color = at >= MDCV_BYTES;
    unsigned s = color ? at - MDCV_BYTES : at;
    if (s + n > MDCV_BYTES) n = (int)(MDCV_BYTES - s);
    l_run_head(l, (uint16_t)((color ? COLORS : PATTERNS) + s), n);
    memcpy(l->b + l->n, (color ? e->vram_col : e->vram_pat) + s, n);
    l->n += n;
    e->refresh_at = (uint16_t)((at + n) % (2 * MDCV_BYTES));
    e->stats.refreshed += (unsigned)n;
}

uint32_t mdcv_backlog(const mdcv_t *e) {
    uint32_t n = 0;
    if (e->dirty)
        for (unsigned j = 0; j < MDCV_BYTES; j++) n += need_pat(e, j) + need_col(e, j);
    for (uint64_t m = e->spat_dirty; m; m &= m - 1) n += 32;
    int len = sat_len(e->want_sat);
    for (int j = 0; j < len; j++) n += e->want_sat[j] != e->vram_sat[j];
    return n;
}

// the name table: name i at place i in each third (it changes never)
static void names_run(mdcv_t *e, list_t *l, int n) {
    int left = 768 - e->names_at;
    if (n > left) n = left;
    l_run_head(l, (uint16_t)(NAMES + e->names_at), n);
    for (int k = 0; k < n; k++) l->b[l->n++] = (uint8_t)(e->names_at + k);
    e->names_at = (uint16_t)(e->names_at + n);
    if (e->names_at == 768) e->names_done = true;
}

// A list: the sprites' size (R1) and the whole sound chip in the vertical
// blank, every time (a list may run twice, and a byte the console misread
// is put right by the next), then the name table until it's done, the
// sprites' bytes, the picture's, and what's left of the time on writing
// the screen again as it is
size_t mdcv_tv_frame(mdcv_t *e, uint8_t *out) {
    list_t l0 = {out, 0, C_START, true}, *l = &l0;
    l_reg(l, 1, 0xE2);                  // 16 x 16 sprites, the screen on, the interrupt on
    e->regs_done = true;
    if (e->tone_n) l_psg(l, e->tone_bytes, e->tone_n);
    while (!e->names_done) {
        int n = room(l);
        if (n < 16 && l->vblank) { l_end_vblank(l); continue; }
        if (n < 1) break;
        names_run(e, l, n);
    }
    while (e->names_done) {
        int n = room(l);
        if (n < 8 && l->vblank) { l_end_vblank(l); continue; }
        if (n < 4 || !sprite_piece(e, l, n)) break;
    }
    bool color;
    unsigned s;
    int m;
    while (e->names_done && next_run(e, &color, &s, &m, 255)) {
        int n = room(l);
        if (n < m && l->vblank) {
            if (n >= 8) put_run(e, l, color, s, n);
            l_end_vblank(l);
            continue;
        }
        if (n < 1) break;
        put_run(e, l, color, s, n < m ? n : m);
    }
    for (int k = 0; k < 2 && e->names_done; k++) {
        int n = room(l);
        if (n < 32) break;
        refresh_run(e, l, n);
    }
    l_end_vblank(l);
    l->t += C_END;
    l->b[l->n++] = 0;
    e->stats.tv_frames++;
    if (l->t > e->stats.t_max) e->stats.t_max = l->t;
    if (!e->dirty) e->stats.settled++;
    return l->n;
}

void mdcv_psg(mdcv_t *e, const uint8_t *bytes, int n) {
    if (n > (int)sizeof e->tone_bytes) n = sizeof e->tone_bytes;
    memcpy(e->tone_bytes, bytes, (size_t)n);
    e->tone_n = (uint8_t)n;
}

void mdcv_prepare(void) {
    if (!colors_ready) colors_init();
    if (!pens_ready) pens_init();
    // the front layer's tiles with no pen 0
    memset(fg_solid, 0, sizeof fg_solid);
    for (int t = 0; t < 512; t++) {
        bool solid = true;
        for (int v = 0; v < 8 && solid; v++)
            for (int u = 0; u < 8; u++)
                if (!((md_fg_rows[t][v] >> (2 * u)) & 3)) { solid = false; break; }
        if (solid) fg_solid[t >> 3] |= (uint8_t)(1u << (t & 7));
    }
    memset(bg_blank, 0, sizeof bg_blank);
    for (int t = 0; t < 512; t++) {
        bool blank = true;
        for (int v = 0; v < 8; v++) blank &= md_bg_rows[t][v] == 0;
        if (blank) bg_blank[t >> 3] |= (uint8_t)(1u << (t & 7));
    }
}

void mdcv_init(mdcv_t *e) {
    memset(e, 0, sizeof *e);
    e->dirty = true;
    e->bands = (1u << (MDCV_BYTES / 256)) - 1;
    e->vram_sat[0] = 0xD0;              // the kernel's (no sprites)
    e->want_sat[0] = 0xD0;
    for (int i = 0; i < MDCV_ENTRIES; i++) e->ex[i] = e->ey[i] = -32768;
    if (!colors_ready) colors_init();
    layout_ready = false;
    layout_init();
    pens_ready = false;                 // (made from the board's PROMs: mdcv_prepare)
    small_clear = false;
}
