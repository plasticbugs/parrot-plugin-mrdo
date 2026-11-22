// mdpad.h -- the controls: the ColecoVision controller's joystick, fire
// buttons and keypad, or a USB pad, as Mr. Do!'s 4-way stick and its
// button (the power ball). Portable, header-only. (Donkey Kong's dkpad.h.)
//
// The stick goes through MAME 0.288's 4-way logic (digital_joystick::
// frame_update in emu/ioport.cpp; mrdo.cpp's stick is PORT_4WAY), once a
// list as MAME does it once a frame: up with down, or left with right,
// count as neither; a diagonal keeps the way that just came on (left held,
// then up too: up), and a diagonal straight from the middle, or from the
// other diagonal, goes across (MAME picks the horizontal axis).
//
// The ColecoVision controller: the joystick moves, either fire button
// throws the ball, keypad * or # is a coin, 1 one player, 2 two players.
// A USB pad: the d-pad or left stick moves, a face button throws, - is a
// coin, + one player. One coin a press, however long it is held: a pulse
// of MDPAD_COIN frames, and the key up MDPAD_COIN_UP before the next.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "gamepad.h"

// the keypad's keys as cvin_decode_key() gives them (cvinput.h)
enum { MDKEY_NONE = -1, MDKEY_STAR = 10, MDKEY_HASH = 11 };

// directions: MAME's joystick bits (JOYDIR_UP, DOWN, LEFT, RIGHT)
enum { MDDIR_UP = 1, MDDIR_DOWN = 2, MDDIR_LEFT = 4, MDDIR_RIGHT = 8 };

// the board's ports (md.h), active low
enum { MDP1_LEFT = 0x01, MDP1_DOWN = 0x02, MDP1_RIGHT = 0x04, MDP1_UP = 0x08, MDP1_FIRE = 0x10, MDP1_START1 = 0x20,
       MDP1_START2 = 0x40 };
enum { MDP2_COIN1 = 0x40 };

typedef struct {
    uint8_t current, previous, way4;    // MAME's m_current, m_previous, m_current4way
    uint8_t coin_left;                  // frames of the coin pulse still to give the game
    uint8_t coin_wait;                  // frames the coin key must still be up before a press counts
} mdpad_t;

#define MDPAD_COIN    6
#define MDPAD_COIN_UP 3

// the USB pad's buttons that throw the ball
#define MDPAD_FIRE_BUTTONS (GP_SOUTH | GP_EAST | GP_WEST | GP_NORTH)

// MAME's digital_joystick::frame_update for a 4-way stick: the 8 ways in
// (MDDIR_ bits), the 4-way's out
static inline uint8_t mdpad_4way(mdpad_t *s, unsigned dirs) {
    s->previous = s->current;
    s->current = (uint8_t)(dirs & 15);
    if ((s->current & (MDDIR_UP | MDDIR_DOWN)) == (MDDIR_UP | MDDIR_DOWN)) s->current &= (uint8_t)~(MDDIR_UP | MDDIR_DOWN);
    if ((s->current & (MDDIR_LEFT | MDDIR_RIGHT)) == (MDDIR_LEFT | MDDIR_RIGHT)) s->current &= (uint8_t)~(MDDIR_LEFT | MDDIR_RIGHT);
    if (s->current != s->previous) {
        s->way4 = s->current;
        if ((s->way4 & (MDDIR_UP | MDDIR_DOWN)) && (s->way4 & (MDDIR_LEFT | MDDIR_RIGHT))) s->way4 ^= s->way4 & s->previous;
        if ((s->way4 & (MDDIR_UP | MDDIR_DOWN)) && (s->way4 & (MDDIR_LEFT | MDDIR_RIGHT))) s->way4 &= (uint8_t)~(MDDIR_UP | MDDIR_DOWN);
    } else {
        s->way4 &= s->current;
    }
    return s->way4;
}

// the console's joystick nibble (low = held: bit 0 up, 1 right, 2 down, 3 left) as MDDIR_ bits
static inline unsigned mdpad_joy_dirs(uint8_t joy) {
    return (!(joy & 1) ? MDDIR_UP : 0) | (!(joy & 2) ? MDDIR_RIGHT : 0) | (!(joy & 4) ? MDDIR_DOWN : 0) |
           (!(joy & 8) ? MDDIR_LEFT : 0);
}

// cvusb_pad_dirs() (GP_UP ...) as MDDIR_ bits
static inline unsigned mdpad_gp_dirs(uint32_t gp) {
    return (gp & GP_UP ? MDDIR_UP : 0) | (gp & GP_DOWN ? MDDIR_DOWN : 0) | (gp & GP_LEFT ? MDDIR_LEFT : 0) |
           (gp & GP_RIGHT ? MDDIR_RIGHT : 0);
}

// One list's inputs. joy: the console's joystick nibble, fire its fire
// buttons (bit 0 left, bit 1 right, low = held), key the keypad
// (cvin_decode_key()). pad_dirs: cvusb_pad_dirs() of a USB pad (0: none),
// pad_buttons its buttons. Sets the board's P1 and P2 (active low).
static inline void mdpad_frame(mdpad_t *s, uint8_t joy, uint8_t fire, int key, uint32_t pad_dirs, uint32_t pad_buttons,
                               uint8_t *p1, uint8_t *p2) {
    uint8_t w = mdpad_4way(s, mdpad_joy_dirs(joy) | mdpad_gp_dirs(pad_dirs));
    uint8_t v1 = 0, v2 = 0;             // (pressed: 1)
    if (w & MDDIR_UP) v1 |= MDP1_UP;
    if (w & MDDIR_LEFT) v1 |= MDP1_LEFT;
    if (w & MDDIR_RIGHT) v1 |= MDP1_RIGHT;
    if (w & MDDIR_DOWN) v1 |= MDP1_DOWN;
    if ((fire & 3) != 3 || (pad_buttons & MDPAD_FIRE_BUTTONS)) v1 |= MDP1_FIRE;
    bool coin = key == MDKEY_STAR || key == MDKEY_HASH || (pad_buttons & GP_MINUS);
    if (key == 1 || (pad_buttons & GP_PLUS)) v1 |= MDP1_START1;
    if (key == 2) v1 |= MDP1_START2;
    if (coin && !s->coin_wait) s->coin_left = MDPAD_COIN;
    if (coin) s->coin_wait = MDPAD_COIN_UP;
    else if (s->coin_wait) s->coin_wait--;
    if (s->coin_left) { v2 |= MDP2_COIN1; s->coin_left--; }
    *p1 = (uint8_t)~v1;
    *p2 = (uint8_t)~v2;
}
