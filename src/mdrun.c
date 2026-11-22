// mdrun.c -- see mdrun.h.
#include "mdrun.h"

#include <string.h>

static mdrun_t *running;
static void (*chained)(void);

// each VBLANK's board, for this list or (past its end) the next
static void vblank(void) {
    mdrun_t *r = running;
    if (chained) chained();
    if (!r) return;
    int k = r->cur ^ (md_time() >= r->target);
    mdcv_board(&r->board[k]);
    r->have[k] = true;
}

void mdrun_start(mdrun_t *r, mdcv_t *cv) {
    memset(r, 0, sizeof *r);
    r->cv = cv;
    running = r;
    chained = md_on_vblank;
    md_on_vblank = vblank;
    mdsnd_init(&r->snd);
    r->target = md_time();
}

size_t mdrun_list(mdrun_t *r, uint8_t *out) {
    r->lists++;
    r->target = (uint64_t)r->lists * MDCV_LIST_CYCLES_Q16 >> 16;
    if (r->have[r->cur ^ 1]) r->cur ^= 1;       // the last run passed this list's VBLANK
    md_run_to(r->target);
    if (r->have[r->cur] && r->rest) {          // after a picture that left tiles, none
        r->have[r->cur] = false;
        r->rest = false;
        r->rested++;
    }
    if (r->have[r->cur] && r->skip) {
        r->have[r->cur] = false;
        r->skipped++;
    }
    if (r->have[r->cur]) {
        r->cv->tiles_most = r->behind ? MDRUN_TILES_BEHIND : 0;
        r->rest = !mdcv_picture(r->cv, &r->board[r->cur]);
        if (r->rest && r->behind) r->hurried++;
        r->have[r->cur] = false;
        r->shown = &r->board[r->cur];
        r->pictures++;
    }
    uint8_t psg[MDSND_BYTES];
    int n = r->quiet ? mdsnd_quiet(&r->snd, psg) : mdsnd_bytes(&r->snd, md_psg, psg);
    mdcv_psg(r->cv, psg, n);
    return mdcv_tv_frame(r->cv, out);
}
