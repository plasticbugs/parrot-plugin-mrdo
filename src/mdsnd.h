// mdsnd: Mr. Do!'s sound on the console. The board has two SN76489s (six
// square tones and two noises at 4.1 MHz); the console has one SN76489A
// (three tones and a noise at 3.58 MHz). Each list carries the console's
// whole chip, worked out from the board's two as they are at the list's
// end:
//
// - the three loudest of the six tones (a tone already playing keeps its
//   channel on a tie, and a tone keeps its channel while it plays), their
//   periods scaled to the console's clock, so they play at the board's
//   pitch;
// - the louder noise, its control byte sent only when it changes (writing
//   it restarts the noise);
// - each attenuation the board's plus MDSND_DOWN steps (2 dB each), and the
//   quietest squeezed into what's left above silence (mdsnd_att), so the
//   board's balance between voices stays and the console is as loud as a
//   cartridge.
//
// Portable C: the plugin and the Mac tests share it.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "md.h"

#define MDSND_BYTES 11                  // at most: 3 x (2 period + 1 attenuation), the noise's 2
#ifndef MDSND_DOWN
#define MDSND_DOWN 3                    // steps quieter than the board's (see mdsnd.c)
#endif

typedef struct {
    int8_t voice[3];                    // the board's tone (chip * 3 + tone) in each console channel (-1: none)
    uint16_t period[3];                 // each channel's period as last sent
    uint8_t noise_ctrl;                 // the noise control byte as last sent (0xff: none yet)
    uint32_t dropped;                   // lists with a tone left out (more than three playing)
} mdsnd_t;

void mdsnd_init(mdsnd_t *s);
// the console's chip for the board's (md_psg) as they are: PSG bytes into
// out (MDSND_BYTES); returns how many
int mdsnd_bytes(mdsnd_t *s, const md_psg_t psg[2], uint8_t *out);
// a board attenuation (0-15) as the console's
uint8_t mdsnd_att(uint8_t a);
// the console's period for a board period (1-1024)
uint16_t mdsnd_period(uint16_t p);
// silence: every channel at 15 (a message, the end)
int mdsnd_quiet(mdsnd_t *s, uint8_t *out);
