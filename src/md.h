// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Aaron Giles
//
// md.h -- the Mr. Do! board (Universal 8201) as MAME 0.288 emulates it
// (src/mame/universal/mrdo.cpp and mrdo_v.cpp, the Z80 core, the two
// SN76489s' registers), with MAME's scheduler, so the Z80 runs the cycles
// MAME's does. Portable C: the plugin and the Mac tests share it.
#ifndef MD_BOARD_H
#define MD_BOARD_H

#include <stdbool.h>
#include <stdint.h>

#define MD_W 240                        // the raw screen, before MAME's ROT270:
#define MD_H 192                        // x 8-247, y 32-223 of the 256 x 256 tilemaps
#define MD_X0 8
#define MD_Y0 32
#define MD_CLOCK 4100000u               // the Z80 and both SN76489s: 8.2 MHz / 2

typedef struct {
	const uint8_t *maincpu;             // 32K: a4-01, c4-02, e4-03, f4-04
	const uint8_t *gfx1;                // 8K: s8-09, u8-10 (the front layer's tiles)
	const uint8_t *gfx2;                // 8K: r8-08, n8-07 (the back layer's)
	const uint8_t *gfx3;                // 8K: h5-05, k5-06 (the sprites)
	const uint8_t *proms;               // 0x60: u02--2, t02--3 (the palette), f10--1 (the sprites' colors)
} md_roms_t;

// the ports as MAME reads them (active low). MAME's defaults: DSW1 0xdf
// (easy, rack test off, special and extra easy, upright, 3 lives), DSW2
// 0xff (1 coin 1 credit on both slots)
typedef struct {
	uint8_t p1;                         // 0x01 left, 0x02 down, 0x04 right, 0x08 up, 0x10 fire, 0x20 start 1, 0x40 start 2, 0x80 tilt
	uint8_t p2;                         // player 2's stick and fire (cocktail), 0x40 coin 1, 0x80 coin 2
	uint8_t dsw1, dsw2;
} md_inputs_t;
#define MD_DSW1 0xdf
#define MD_DSW2 0xff
extern md_inputs_t md_in;

void md_init(const md_roms_t *roms);    // power on
void md_frame(void);                    // run to the next VBLANK start

// The cart's way: run to the Z80's cycle `until` (from power on), stopping
// at the first of MAME's timeslice ends at or past it. md_on_vblank, if
// set, is called at each VBLANK start (the picture is the board as it is
// then), before the IRQ is raised.
void md_run_to(uint64_t until);
uint64_t md_time(void);                 // where the board is, in Z80 cycles
extern void (*md_on_vblank)(void);

// RAM, as the Z80 sees it
extern uint8_t md_bgram[0x800];         // 0x8000-0x87ff: attributes, then codes
extern uint8_t md_fgram[0x800];         // 0x8800-0x8fff
extern uint8_t md_spriteram[0x100];     // 0x9000-0x90ff
extern uint8_t md_ram[0x1000];          // 0xe000-0xefff
extern uint8_t md_flip, md_scrollx, md_scrolly;   // 0x9800 bit 0; the back layer's scroll (as set, flip applied)
extern uint32_t md_frames;              // VBLANKs so far

// the two SN76489s' registers, as MAME's sn76496.cpp keeps them
typedef struct {
	uint16_t reg[8];                    // tone 0, vol 0, tone 1, vol 1, tone 2, vol 2, noise, vol 3
	uint8_t last;                       // the register a data byte goes to
	uint16_t period[4];
} md_psg_t;
extern md_psg_t md_psg[2];
// every write to either chip, with its time (attoseconds from power on,
// as MAME's machine time), tests and the sound's model only
extern void (*md_on_psg)(int chip, uint8_t data, uint64_t sec, int64_t atto);

// the picture: MAME's screen bitmap (raw, 240 x 192) as palette entries
// (0-255: the tiles' pens directly, the sprites' through their PROM);
// md_rgb[] is each as MAME's resistor network makes it
void md_render(uint8_t fb[MD_H][MD_W]);
extern uint32_t md_rgb[256];            // 0xRRGGBB
// the graphics, decoded and turned as MAME shows the game (ROT270): row v
// of a tile is its column 7 - v, its pixel u (bits 2u) the tile's line u;
// a sprite's the same in 16 (row v: column 15 - v)
extern uint16_t md_fg_rows[512][8];     // gfx1: the front layer
extern uint16_t md_bg_rows[512][8];     // gfx2: the back layer
extern uint32_t md_sprite_rows[128][16];
extern uint8_t md_sprite_color[64];     // a sprite pen (color * 4 + pen) as a palette entry

// for the tests
uint64_t md_cycles(void);               // the Z80's cycles so far
uint8_t md_peek(uint16_t a);            // as the Z80 reads, without side effects
extern void (*md_on_prot)(uint16_t hl, uint8_t value);   // each read of the protection (0x9803)

#endif
