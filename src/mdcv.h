// mdcv: the cart's side of Mr. Do! on the ColecoVision. Portable C (no
// pico-sdk), used by the plugin and by the Mac tests.
//
// The console runs the SDK's frame kernel (sdk/gbcv/kernel/gbkernel.asm):
// each TV frame it takes a command list from the cart and runs it. This
// makes those lists from the board's RAM (md.h) and its two SN76489s:
//
//   once:                         mdcv_init(e)
//   after md_init:                mdcv_prepare()
//   at each VBLANK the cart uses: mdcv_picture(e, board)   (or mdcv_canvas for a message)
//   each list:                    mdcv_psg(e, bytes, n)    (mdsnd.h's)
//                                 len = mdcv_tv_frame(e, list)
//
// The picture. MAME shows the board's 240 x 192 turned (ROT270): 192 wide
// and 240 high, 30 rows of 24 tiles. The playfield is rows 2 to 27 (208
// lines), too tall for the TMS9918's 192, so the picture is scaled by 7/8
// both ways (each 8 x 8 tile to 7 x 7, the middle two lines and columns
// made one with the SDK's cvscale rules): the playfield is 168 x 182, in
// the middle of the screen from x 48, the 8-pixel places' edges. The
// scores, TOP, the lives, the EXTRA letters and the scene number go to
// the side margins in pieces (layout[] in mdcv.c), at the same scale.
// Graphics II: each 8 x 1 pixels in two colors.
//
// Each of the screen's tiles is the front layer's tile over the back
// layer's (with its scroll), as MAME draws them; one is drawn again when
// what it is made of changes. The sprites are scaled one by one (16 x 16
// to 14 x 14), so they keep their shape as they move. A moving one (Mr.
// Do first, in two colors) gets a TMS9918 sprite for its main color where
// a line has room (4 a line, never more, so nothing flickers); the rest
// of it, and the sprites that stay put (the apples), go in the bitmap.
//
// A list carries the bytes that differ from what the console holds, the
// sprites' first, as many as the frame has time for, and the whole sound
// chip (mdsnd.h).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "md.h"

#define MDCV_W      256
#define MDCV_H      192
#define MDCV_BYTES  6144            // pattern bytes, and as many color bytes
#define MDCV_LIST_MAX 3000
#define MDCV_LIST_T (262 * 228)     // a list's length in the console's T (3,579,545 a second): a TV frame
#define MDCV_ENTRIES 64             // the board's sprites
#define MDCV_COLS   24              // MAME's picture, turned: 24 x 30 tiles
#define MDCV_ROWS   30
#define MDCV_MRDO_CODES 0x24            // sprite codes below it are Mr. Do (two TMS9918 sprites first)
// the most of the picture's tiles a picture draws again; the rest, rows at
// a time, go to the next (mdrun.c skips a list between)
#define MDCV_TILES  360
// the board's Z80 cycles (4.1 MHz) in a list, << 16
#define MDCV_LIST_CYCLES_Q16 ((uint64_t)MDCV_LIST_T * MD_CLOCK * 65536u / 3579545u)

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define MDCV_HOT __attribute__((section(".time_critical.mdcv")))
#else
#define MDCV_HOT
#endif

typedef struct {
    uint32_t tv_frames, pictures, pat_bytes, col_bytes, spr_bytes, runs, refreshed;
    uint32_t settled;               // lists that ended with nothing left to send
    uint32_t t_max;                 // the longest list, in T
    uint32_t tiles;                 // tiles drawn again
    uint32_t deferred;              // pictures that left changed tiles to the next
    uint32_t cells;                 // 8 x 1 places made again
    uint32_t hw, hw_refused;        // TMS9918 sprites given, and moving ones a line had no room for
} mdcv_stats_t;

typedef struct {
    // the console's VRAM as the lists so far leave it, and the newest picture
    uint8_t vram_pat[MDCV_BYTES], vram_col[MDCV_BYTES];
    uint8_t want_pat[MDCV_BYTES], want_col[MDCV_BYTES];
    uint8_t vram_sat[128], want_sat[128];       // the sprites' attributes (0x1B00)
    uint8_t vram_spat[64][32], want_spat[64][32];   // their patterns, 16 x 16 (0x3800)
    uint64_t spat_dirty;            // the patterns that differ (a bit each)
    bool regs_done;                 // the sprites' registers set (16 x 16, their tables)
    bool names_done;
    uint16_t names_at;
    uint16_t cursor;                // where the next list's scan starts
    uint16_t refresh_at;
    bool dirty;                     // want differs from vram somewhere (or may)
    uint32_t bands;                 // the same, for each band of 8 lines (256 bytes)

    // the picture as it was made last
    bool pic_valid;
    uint32_t key_seen[MDCV_ROWS][MDCV_COLS];    // what each tile was made of (a hash)
    uint32_t pending[MDCV_ROWS];    // tiles changed but not drawn yet (MDCV_TILES), row by row
    uint8_t row_next;               // the row the next picture starts at
    uint16_t tiles_most;            // the most tiles the next picture draws (0: MDCV_TILES; mdrun.c's)
    uint32_t cells_prev[24];        // the 8 x 8 places the sprites were in
    uint32_t panel_key;             // the sprites over the EXTRA box, as last drawn (a hash)
    int16_t ex[MDCV_ENTRIES], ey[MDCV_ENTRIES];     // each sprite's place last time (-32768: not shown)
    bool hw[MDCV_ENTRIES];          // had a TMS9918 sprite last time
    uint8_t still[MDCV_ENTRIES];    // pictures since it last moved

    // the sound: the PSG bytes the next list carries
    uint8_t tone_bytes[16];
    uint8_t tone_n;
    mdcv_stats_t stats;
} mdcv_t;

void mdcv_init(mdcv_t *e);
// the colors of the board's pens, from its PROMs (after md_init), before
// the first picture
void mdcv_prepare(void);
// room the plugin may use before the first mdcv_picture (a message's
// canvas, the card's reads); mdcv_canvas and the sound leave it alone
uint8_t *mdcv_scratch(size_t *n);

// what a picture is made from: the two layers' RAM, sprite RAM, the
// scroll and the flip, at a VBLANK
typedef struct {
    uint8_t bg[0x800], fg[0x800], spr[0x100];
    uint8_t scrollx, scrolly, flip;
} mdcv_board_t;
void mdcv_board(mdcv_board_t *b);       // the board as it is
// a new picture of b; false: it left tiles for the next
bool mdcv_picture(mdcv_t *e, const mdcv_board_t *b);
// a new picture: 256 x 192 pixels, a TMS9918 color each (1-15); for messages
void mdcv_canvas(mdcv_t *e, const uint8_t *px);

// the next list's sound: the PSG bytes it carries (n of them, 16 at most)
void mdcv_psg(mdcv_t *e, const uint8_t *bytes, int n);

// the next list into out (MDCV_LIST_MAX bytes); returns its length
size_t mdcv_tv_frame(mdcv_t *e, uint8_t *out);

// the picture the console shows once the lists so far have run, sprites
// and all, a TMS9918 color a pixel (tests, previews)
void mdcv_screen(const mdcv_t *e, uint8_t *px);
// the picture before the TMS9918's limits: the board's colors as TMS9918
// colors, scaled and laid out, every pixel its own color (tests, previews)
void mdcv_ideal(uint8_t *px);
// the tiles as scaled and laid out, before the sprites, a TMS9918 color a
// pixel (tests)
void mdcv_scaled(uint8_t *px);
// bytes the console still needs (tests; a whole scan)
uint32_t mdcv_backlog(const mdcv_t *e);
// the layout's pieces of MAME's picture scaled by 7/8: its tiles' columns
// and rows, and where the piece goes (tests; the EXTRA box's panel isn't one)
int mdcv_pieces(void);
void mdcv_layout(int i, int *c0, int *r0, int *nc, int *nr, int *x, int *y);
// the TMS9918's colors as 0xRRGGBB (previews)
extern const uint32_t mdcv_tms_rgb[16];
// the board's pens (md_rgb) as TMS9918 colors, and the sprites' (color * 4 + pen)
extern uint8_t mdcv_pen[256];
extern uint8_t mdcv_spen[64];
// moving sprites' main colors as the TMS9918's sprites (true), or all in
// the bitmap (tests: the two compared)
extern bool mdcv_sprites;
