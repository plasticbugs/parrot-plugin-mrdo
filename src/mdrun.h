// mdrun: the cart's loop, a list at a time, shared by the plugin and the
// Mac tests so both run the board the same way. Portable. (Donkey Kong's
// dkrun.c.)
//
// Each list runs the board for the list's time (MDCV_LIST_T of the
// console's T: 16.69 ms, a hair more than the board's 16.68 ms frame), to a
// cycle count kept from the start so nothing drifts. So the game runs at
// its own speed whatever the pictures cost: a picture is made from the
// board as it is, and when the cart has no time for one it skips it.
//
// The picture: the board at the last VBLANK in the list's time. The board
// stops at the first of MAME's timeslice ends past the list's end, so a run
// may pass the next list's VBLANK too: the board is copied at each VBLANK
// and the copy kept for the list it belongs to. About one frame in 3,000 is
// never shown (59.94 frames a second, 59.92 lists). A picture that changes
// more than MDCV_TILES tiles leaves the rest for the next picture, and the
// list after it makes none. A list made while the plugin has no list
// waiting (`behind`: the last one went to the console the moment it was
// done) draws at most MDRUN_TILES_BEHIND.
//
// The sound: the board's two chips as they are at the list's end, as the
// console's (mdsnd.h), the whole chip in every list.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "md.h"
#include "mdcv.h"
#include "mdsnd.h"

#define MDRUN_TILES_BEHIND 96           // the most tiles a picture made behind draws

typedef struct {
    mdcv_t *cv;
    uint32_t lists;                     // since the start
    uint64_t target;                    // the Z80 cycle this list runs to
    uint32_t pictures;
    uint32_t rested;                    // lists with no picture, after one that left tiles
    uint32_t hurried;                   // pictures made behind that left tiles for later
    uint32_t skipped;                   // pictures not made (skip set)
    bool rest;
    bool behind;                        // set by the caller before each list (the tests leave it false)
    bool skip;                          // set by the caller: no picture this list (the cart is short of time)
    bool quiet;                         // set by the caller: the sound off
    mdsnd_t snd;
    mdcv_board_t board[2];              // the board at the VBLANK for this list ([cur]), and one past its end
    bool have[2];
    uint8_t cur;
    const mdcv_board_t *shown;          // the one the last picture was made from (for the tests)
} mdrun_t;

// the board started (md_init done)
void mdrun_start(mdrun_t *r, mdcv_t *cv);
// one list: the board for its time, then the list into out; returns its length
size_t mdrun_list(mdrun_t *r, uint8_t *out);
