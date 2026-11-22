// arm_bench.c -- the cart's code for armcount.py: what a list (a TV frame)
// costs on the Cortex-M33, counted in instructions on Unicorn. Built bare
// (no SDK) with the plugin's flags (armcount.sh). The Python side puts the
// set's files in the arrays below and the game script (mdscript.py's
// frames, ports and bits) in bench_script, calls bench_init() once and
// bench_list() for each list. The script's inputs are set at the VBLANKs,
// as cart_host -fscript and MAME set them, so the game is MAME's. (Donkey
// Kong's.)
#include <string.h>

#include "md.h"
#include "mdcv.h"
#include "mdrun.h"

uint8_t bench_maincpu[0x8000], bench_gfx1[0x2000], bench_gfx2[0x2000], bench_gfx3[0x2000], bench_proms[0x60];
uint32_t bench_script[1024][3];                 // frame, port (1 p1, 2 p2), bits pressed
uint32_t bench_script_n;
uint8_t bench_behind;                           // armcount.py's queue: the last list was published at once
uint32_t bench_len, bench_pictures, bench_hurried;
static md_roms_t roms;
static mdcv_t cv;
static mdrun_t run;
uint8_t bench_out[MDCV_LIST_MAX];               // the last list (armcount.py reads it back)

static void inputs(void) {
    for (uint32_t i = 0; i < bench_script_n; i++) {
        if (bench_script[i][0] != md_frames) continue;
        if (bench_script[i][1] == 1) md_in.p1 = (uint8_t)(~bench_script[i][2] & 0x7f) | 0x80;
        if (bench_script[i][1] == 2) md_in.p2 = (uint8_t)~bench_script[i][2];
    }
}

void bench_init(void) {
#if defined(__arm__)
    volatile uint32_t *cpacr = (volatile uint32_t *)0xE000ED88;     // the FPU on (CP10, CP11)
    *cpacr |= 0xFu << 20;
#endif
    roms = (md_roms_t){bench_maincpu, bench_gfx1, bench_gfx2, bench_gfx3, bench_proms};
    mdcv_init(&cv);
    md_init(&roms);
    md_in.p1 = md_in.p2 = 0xff;
    mdcv_prepare();
    md_on_vblank = inputs;
    mdrun_start(&run, &cv);
}

void bench_list(void) {
    run.behind = bench_behind;
    bench_len = (uint32_t)mdrun_list(&run, bench_out);
    bench_pictures = run.pictures;
    bench_hurried = run.hurried;
}

void _exit(int x) { (void)x; for (;;); }
