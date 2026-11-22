// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Aaron Giles
//
// md.c -- the Mr. Do! board as MAME 0.288 emulates it, in C for the cart:
//
//   mrdo.cpp, mrdo_v.cpp (Nicola Salmoria): the memory map, the inputs,
//     the protection's read, the palette, the tiles and the sprites
//   tilemap.cpp (Aaron Giles): the two layers' scroll and flip
//   sn76496.cpp (Nicola Salmoria): the two chips' registers and their
//     READY timer
//   schedule.cpp, diexec.cpp, screen.cpp (Aaron Giles), sound.cpp: MAME's
//     timeslices for one CPU (the 60 Hz quantum), the timers, VBLANK, the
//     IRQ's HOLD_LINE and input line events, the streams' 50 Hz update
//
// It is the Donkey Kong plugin's dk.c cut down to one CPU. Times are MAME's
// attotimes as attoseconds from a whole second (epoch), moved on a second
// at a time between timeslices: the same sums MAME does on (seconds,
// attoseconds), in one 64-bit number. MAME's license (BSD-3-Clause) is in
// README.md.
#include "md.h"

#include <string.h>

#include "z80.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#define MD_HOT __attribute__((section(".time_critical.md")))
#else
#define MD_HOT
#endif

// ---------------------------------------------------------------------------
// time

typedef int64_t at_t;                   // attoseconds since the epoch (epoch_s seconds)
#define AS_PER_SEC 1000000000000000000LL
#define AT_NEVER INT64_MAX
static uint32_t epoch_s;

// The Z80's cycle c as a time: the first attosecond (from power on) at
// which floor(t * 4.1e6 / 1e18) reaches c, as (seconds, attoseconds).
// 1e18 / 4.1e6 = 243,902,439,024 + 16/41, so no 64-bit divide is needed
// (the M33 has none).
static void cycle_time(uint64_t c, uint64_t *s, int64_t *a) {
	uint64_t q = c / MD_CLOCK;          // (a divide, once a list)
	uint32_t r = (uint32_t)(c - q * MD_CLOCK);
	*s = q;
	*a = (int64_t)r * 243902439024ll + (int64_t)((r * 16u + 40u) / 41u);
}

#define PIX_AS (AS_PER_SEC / 4900000)   // HZ_TO_ATTOSECONDS(19.6 MHz / 4)
#define HTOTAL 312
#define VTOTAL 262
#define VBSTART 224
#define VBEND 32
#define SCAN_AS (PIX_AS * HTOTAL)
#define FRAME_AS (SCAN_AS * VTOTAL)
#define VBLANK_AS (SCAN_AS * (VTOTAL - (VBSTART - VBEND)))
#define QUANTUM_AS (AS_PER_SEC / 60)    // attotime::from_hz(60): no maximum quantum is set
#define READY_AS (AS_PER_SEC / (MD_CLOCK / 32))     // from_hz(clock / (4 * 8)): the SN76489s' READY
#define SND50_AS (AS_PER_SEC / 50)

static const md_roms_t *roms;
md_inputs_t md_in = { 0xff, 0xff, MD_DSW1, MD_DSW2 };
uint8_t md_bgram[0x800], md_fgram[0x800], md_spriteram[0x100], md_ram[0x1000];
uint8_t md_flip, md_scrollx, md_scrolly;
uint32_t md_frames;
md_psg_t md_psg[2];
void (*md_on_vblank)(void);
void (*md_on_psg)(int chip, uint8_t data, uint64_t sec, int64_t atto);
void (*md_on_prot)(uint16_t hl, uint8_t value);
static uint8_t zero_page[0x100];        // unmapped reads: 0
static uint8_t sink[0x100];             // writes that go nowhere

// ---------------------------------------------------------------------------
// the scheduler (src/emu/schedule.cpp, src/emu/diexec.cpp), for the Z80 alone

#define Z_AS (AS_PER_SEC / MD_CLOCK)    // 243,902,439,024
#define Z_SHIFT 7
#define Z_DIV ((uint32_t)(Z_AS >> Z_SHIFT))     // 1,905,487,804
_Static_assert(Z_DIV < (1u << 31) && (Z_AS >> (Z_SHIFT - 1)) >= (1ll << 31), "the Z80's divshift");

// MAME's divu_64x32(delta >> divshift, divisor), without the library's
// 64-bit divide: x times 2^62 / d, one short at most, put right. Past
// 2^40, the divide.
static inline __attribute__((always_inline)) int div_z(uint64_t x) {
	if (__builtin_expect(x >> 40 != 0, 0)) return (int)(x / Z_DIV);
	const uint32_t m = (uint32_t)((1ull << 62) / Z_DIV);   // d > 2^30: m < 2^32
	uint32_t xl = (uint32_t)x, xh = (uint32_t)(x >> 32);
	uint64_t t = (uint64_t)xh * m + (((uint64_t)xl * m) >> 32);
	uint32_t q = (uint32_t)(t >> 30);
	if (x - (uint64_t)q * Z_DIV >= Z_DIV) q++;
	return (int)q;
}

static at_t z_local;                    // the Z80's m_localtime
static uint64_t z_total;                // its m_totalcycles
static bool executing;
static at_t basetime;

static void abort_timeslice(void) {     // device_scheduler::abort_timeslice
	if (executing) z80_abort();
}

// machine().time(): the timer's time in a callback, the Z80's while it runs, else the base
static bool in_callback;
static at_t cb_expire;
static at_t now(void) {
	if (in_callback) return cb_expire;
	if (executing) return z_local + (at_t)z80_done() * Z_AS;
	return basetime;
}

// ---- timers: a list in expiry order, ties first come first ---------------------------------
enum {
	TM_SND50,                           // the sound manager's streams update (made first)
	TM_VBSTART, TM_VBEND, TM_SCAN0,     // the screen's
	TM_READY1, TM_READY2,               // the SN76489s' READY
	TM_SYNC,                            // temporary timers (synchronize()) from here
	TM_COUNT = TM_SYNC + 8
};

typedef struct {
	at_t expire, period;
	int8_t next;                        // the next in the list, -1 at its end
	bool enabled, listed, used;
	int param;
} tmr_t;

static tmr_t tm[TM_COUNT];
static int tm_head = -1;
static int cb_timer = -1;
static bool cb_modified;

static void tm_remove(int i) {
	if (!tm[i].listed) return;
	if (tm_head == i) tm_head = tm[i].next;
	else {
		int p = tm_head;
		while (tm[p].next != i) p = tm[p].next;
		tm[p].next = tm[i].next;
	}
	tm[i].listed = false;
}

// timer_list_insert: before the first that expires later (a disabled or never one isn't listed)
static void tm_insert(int i) {
	tmr_t *t = &tm[i];
	if (!t->enabled || t->expire == AT_NEVER) return;
	int prev = -1, cur = tm_head;
	while (cur >= 0 && tm[cur].expire <= t->expire) { prev = cur; cur = tm[cur].next; }
	t->next = (int8_t)cur;
	if (prev < 0) tm_head = i;
	else tm[prev].next = (int8_t)i;
	t->listed = true;
}

static inline at_t head_expire(void) { return tm_head >= 0 ? tm[tm_head].expire : AT_NEVER; }

static void tm_adjust(int i, at_t delay, int param, at_t period) {
	tmr_t *t = &tm[i];
	if (in_callback && cb_timer == i) cb_modified = true;
	t->param = param;
	t->enabled = true;
	t->used = true;
	if (delay < 0) delay = 0;
	t->expire = delay == AT_NEVER ? AT_NEVER : now() + delay;
	t->period = period;
	tm_remove(i);
	tm_insert(i);
	if (tm_head == i) abort_timeslice();
}

static void synchronize(int param) {
	for (int i = TM_SYNC; i < TM_COUNT; i++) {
		if (tm[i].used) continue;
		tm[i].used = true;
		tm[i].param = param;
		tm[i].period = AT_NEVER;
		tm[i].expire = now();
		tm[i].enabled = true;
		tm_insert(i);
		if (tm_head == i) abort_timeslice();
		return;
	}
}

// ---- the IRQ line (device_input::set_state_synced): events, applied by a timer now
enum { CLEAR_LINE = 0, ASSERT_LINE = 1, HOLD_LINE = 2 };
static struct { uint8_t q[32]; int n; } inq;
static int irq_curstate;

static void empty_event_queue(void) {
	for (int i = 0; i < inq.n; i++) {
		irq_curstate = inq.q[i];
		z80_set_irq(irq_curstate != CLEAR_LINE ? ASSERT_LINE : CLEAR_LINE);
	}
	inq.n = 0;
}

static void set_irq_line(int state) {
	if (inq.n == (int)sizeof inq.q) {   // full: applied now (MAME logs it)
		inq.n--;
		empty_event_queue();
	}
	inq.q[inq.n++] = (uint8_t)state;
	if (inq.n == 1) synchronize(0);
}

// standard_irq_callback: a HOLD_LINE cleared as the Z80 takes it; the vector 0xff
uint8_t md_irq_ack(void) {
	if (irq_curstate == HOLD_LINE) {
		z80_set_irq(CLEAR_LINE);
		irq_curstate = CLEAR_LINE;
	}
	return 0xff;
}
uint8_t md_io_in(uint16_t port) { (void)port; return 0; }
void md_io_out(uint16_t port, uint8_t d) { (void)port; (void)d; }
void md_busack(int state) { (void)state; }

// ---------------------------------------------------------------------------
// the SN76489s' registers (sn76496_base_device::write)

static void psg_write(int c, uint8_t data) {
	md_psg_t *p = &md_psg[c];
	if (md_on_psg) {
		at_t t = now();
		uint64_t s = epoch_s;
		while (t >= AS_PER_SEC) { t -= AS_PER_SEC; s++; }
		md_on_psg(c, data, s, t);
	}
	int r;
	if (data & 0x80) {
		r = (data & 0x70) >> 4;
		p->last = (uint8_t)r;
		p->reg[r] = (uint16_t)((p->reg[r] & 0x3f0) | (data & 0x0f));
	} else r = p->last;
	int ch = r >> 1;
	switch (r) {
	case 0: case 2: case 4:
		if ((data & 0x80) == 0) p->reg[r] = (uint16_t)((p->reg[r] & 0x0f) | ((data & 0x3f) << 4));
		p->period[ch] = p->reg[r] ? p->reg[r] : 0x400;
		if (r == 4 && (p->reg[6] & 3) == 3) p->period[3] = (uint16_t)(p->period[2] << 1);
		break;
	case 1: case 3: case 5: case 7:
		if ((data & 0x80) == 0) p->reg[r] = (uint16_t)((p->reg[r] & 0x3f0) | (data & 0x0f));
		break;
	case 6:
		if ((data & 0x80) == 0) p->reg[r] = (uint16_t)((p->reg[r] & 0x3f0) | (data & 0x0f));
		p->period[3] = (uint16_t)((p->reg[6] & 3) == 3 ? p->period[2] << 1 : 1 << (5 + (p->reg[6] & 3)));
		break;
	}
	// set_ready_state(0) (READY goes nowhere on this board) and the timer that raises it
	tm_adjust(TM_READY1 + c, READY_AS, 0, AT_NEVER);
}

// ---------------------------------------------------------------------------
// the Z80's memory (main_map)

uint8_t md_rd(uint16_t a) {
	switch (a) {
	case 0x9803: {                      // protection_r: MAME's ROM[HL] (the 64K region: 0 from 0x8000)
		uint16_t hl = z80_hl();
		uint8_t v = hl < 0x8000 ? roms->maincpu[hl] : 0;
		if (md_on_prot) md_on_prot(hl, v);
		return v;
	}
	case 0xa000: return md_in.p1;
	case 0xa001: return md_in.p2;
	case 0xa002: return md_in.dsw1;
	case 0xa003: return md_in.dsw2;
	default: return 0;
	}
}

void md_wr(uint16_t a, uint8_t d) {
	if (a >= 0xf800) {                  // scrolly_w: not flipped by the flip (so it's put back)
		md_scrolly = md_flip ? (uint8_t)(256 - d) : d;
		return;
	}
	if (a >= 0xf000) { md_scrollx = d; return; }
	switch (a) {
	case 0x9800: md_flip = d & 1; break;       // bits 1-3: the playfield's priority, which MAME leaves out
	case 0x9801: psg_write(0, d); break;
	case 0x9802: psg_write(1, d); break;
	default: break;
	}
}

static void map_pages(void) {
	for (int p = 0; p < 256; p++) {
		z80_rd_page[p] = zero_page;
		z80_wr_page[p] = sink;
		if (p < 0x80) z80_rd_page[p] = roms->maincpu + (p << 8);
		else if (p < 0x88) z80_rd_page[p] = z80_wr_page[p] = md_bgram + ((p - 0x80) << 8);
		else if (p < 0x90) z80_rd_page[p] = z80_wr_page[p] = md_fgram + ((p - 0x88) << 8);
		else if (p == 0x90) z80_wr_page[p] = md_spriteram;     // write only: reads 0
		else if (p == 0x98) z80_rd_page[p] = 0, z80_wr_page[p] = 0;
		else if (p == 0xa0) z80_rd_page[p] = 0;
		else if (p >= 0xe0 && p < 0xf0) z80_rd_page[p] = z80_wr_page[p] = md_ram + ((p - 0xe0) << 8);
		else if (p >= 0xf0) z80_wr_page[p] = 0;
	}
}

uint8_t md_peek(uint16_t a) {
	const uint8_t *p = z80_rd_page[a >> 8];
	if (p) return p[a & 0xff];
	switch (a) {
	case 0xa000: return md_in.p1;
	case 0xa001: return md_in.p2;
	case 0xa002: return md_in.dsw1;
	case 0xa003: return md_in.dsw2;
	default: return 0;
	}
}

// ---------------------------------------------------------------------------
// video (mrdo_v.cpp)

uint32_t md_rgb[256];
uint16_t md_fg_rows[512][8];
uint16_t md_bg_rows[512][8];
uint32_t md_sprite_rows[128][16];
uint8_t md_sprite_color[64];

static void palette_init(void) {
	const int R1 = 150, R2 = 120, R3 = 100, R4 = 75, pull = 220;
	const float potadjust = 0.7f;       // the diode's drop
	float pot[16];
	int weight[16];
	for (int i = 0x0f; i >= 0; i--) {
		float par = 0;
		if (i & 1) par += 1.0f / (float)R1;
		if (i & 2) par += 1.0f / (float)R2;
		if (i & 4) par += 1.0f / (float)R3;
		if (i & 8) par += 1.0f / (float)R4;
		if (par) {
			par = 1 / par;
			pot[i] = pull / (pull + par) - potadjust;
		} else pot[i] = 0;
		weight[i] = (int)(0xff * pot[i] / pot[0x0f]);
		if (weight[i] < 0) weight[i] = 0;
	}
	const uint8_t *prom = roms->proms;
	for (int i = 0; i < 0x100; i++) {
		int a1 = ((i >> 3) & 0x1c) + (i & 0x03) + 0x20;
		int a2 = (i & 0x1c) + (i & 0x03);
		int r = weight[((prom[a1] >> 0) & 3) + (((prom[a2] >> 0) & 3) << 2)];
		int g = weight[((prom[a1] >> 2) & 3) + (((prom[a2] >> 2) & 3) << 2)];
		int b = weight[((prom[a1] >> 4) & 3) + (((prom[a2] >> 4) & 3) << 2)];
		md_rgb[i] = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
	}
	// the sprites' pens (0x100 + color * 4 + pen) through the f10 PROM
	for (int i = 0; i < 0x40; i++) {
		uint8_t c = prom[0x40 + (i & 0x1f)];
		c = (i & 0x20) ? c >> 4 : c & 0x0f;
		md_sprite_color[i] = (uint8_t)(c + ((c & 0x0c) << 3));
	}
}

// The graphics decoded turned the way MAME shows the game (ROT270): row v
// of a tile is its column 7 - v, pixel u of the row its line u (2 bits
// each, pixel u at bits 2u); a sprite's the same in 16
static void gfx_init(void) {
	// charlayout: 2 planes, the first half's bit the pen's high bit; x 0 is a byte's bit 0
	for (int l = 0; l < 2; l++) {
		const uint8_t *g = l ? roms->gfx2 : roms->gfx1;
		uint16_t (*rows)[8] = l ? md_bg_rows : md_fg_rows;
		for (int t = 0; t < 512; t++)
			for (int v = 0; v < 8; v++) {
				int x = 7 - v;
				uint16_t row = 0;
				for (int y = 0; y < 8; y++) {
					uint8_t hi = g[t * 8 + y], lo = g[0x1000 + t * 8 + y];
					row |= (uint16_t)(((((hi >> x) & 1) << 1) | ((lo >> x) & 1)) << (2 * y));
				}
				rows[t][v] = row;
			}
	}
	// spritelayout: 4 bytes a line, 4 pixels a byte; pixel k of a byte: the pen's high bit at bit k, low at bit k + 4
	const uint8_t *s = roms->gfx3;
	for (int n = 0; n < 128; n++)
		for (int v = 0; v < 16; v++) {
			int x = 15 - v, k = x & 3;
			uint32_t row = 0;
			for (int y = 0; y < 16; y++) {
				uint8_t b = s[n * 64 + y * 4 + (x >> 2)];
				int pen = (((b >> k) & 1) << 1) | ((b >> (k + 4)) & 1);
				row |= (uint32_t)pen << (2 * y);
			}
			md_sprite_rows[n][v] = row;
		}
}

// screen_update_mrdo: 0, the back layer (scrolled), the front, the
// sprites (the last in RAM first), pen 0 clear but in a forced tile
static inline int layer_pen(const uint8_t *ram, uint16_t (*rows)[8], int lx, int ly, int *color) {
	int ti = ((ly >> 3) & 31) * 32 + ((lx >> 3) & 31);
	uint8_t attr = ram[ti];
	int code = ram[0x400 + ti] + ((attr & 0x80) << 1);
	*color = attr & 0x3f;
	int pen = (rows[code][7 - (lx & 7)] >> (2 * (ly & 7))) & 3;
	return pen || (attr & 0x40) ? pen | 4 : 0;   // bit 2: drawn
}

void md_render(uint8_t fb[MD_H][MD_W]) {
	for (int y = 0; y < MD_H; y++) {
		int sy = y + MD_Y0;
		for (int x = 0; x < MD_W; x++) {
			int sx = x + MD_X0;
			int bx, by, fx, fy;
			if (!md_flip) {
				bx = (sx + md_scrollx) & 255; by = (sy + md_scrolly) & 255;
				fx = sx; fy = sy;
			} else {                    // effective_rowscroll's flipped sums: the pixmap is the map turned
				bx = 255 - ((sx - md_scrollx) & 255); by = 255 - ((sy - md_scrolly) & 255);
				fx = 255 - sx; fy = 255 - sy;
			}
			int c, p = layer_pen(md_bgram, md_bg_rows, bx, by, &c);
			uint8_t v = 0;
			if (p) v = (uint8_t)(c * 4 + (p & 3));
			p = layer_pen(md_fgram, md_fg_rows, fx, fy, &c);
			if (p) v = (uint8_t)(c * 4 + (p & 3));
			fb[y][x] = v;
		}
	}
	for (int offs = 0xfc; offs >= 0; offs -= 4) {
		const uint8_t *s = md_spriteram + offs;
		if (!s[1]) continue;
		int code = s[0] & 0x7f, color = s[2] & 0x0f, flipx = s[2] & 0x10, flipy = s[2] & 0x20;
		int x0 = s[3], y0 = 256 - s[1];
		for (int j = 0; j < 16; j++) {
			int sy = y0 + j - MD_Y0;
			if (sy < 0 || sy >= MD_H) continue;
			int jj = flipy ? 15 - j : j;
			for (int i = 0; i < 16; i++) {
				int sx = x0 + i - MD_X0;
				if (sx < 0 || sx >= MD_W) continue;
				int ii = flipx ? 15 - i : i;
				int pen = (md_sprite_rows[code][15 - ii] >> (2 * jj)) & 3;
				if (pen) fb[sy][sx] = md_sprite_color[color * 4 + pen];
			}
		}
	}
}

// ---------------------------------------------------------------------------
// the screen's timers

static at_t vblank_start_time;
static bool frame_done;

static at_t time_until_pos(int v) {
	v += VTOTAL - VBSTART;
	v %= VTOTAL;
	int64_t target = (int64_t)v * SCAN_AS;
	int64_t cur = now() - vblank_start_time;
	if (target <= cur + PIX_AS / 2) target += FRAME_AS;
	while (target <= cur) target += FRAME_AS;
	return target - cur;
}

static void cb_vbstart(void) {
	vblank_start_time = now();
	md_frames++;                        // video().frame_update(): the picture is RAM as it is now
	frame_done = true;
	if (md_on_vblank) md_on_vblank();
	set_irq_line(HOLD_LINE);            // the screen's callbacks: irq0_line_hold
	tm_adjust(TM_VBSTART, time_until_pos(VBSTART), 0, AT_NEVER);
	tm_adjust(TM_VBEND, vblank_start_time + VBLANK_AS - now(), 0, AT_NEVER);
}

static MD_HOT void execute_timers(void) {
	while (tm_head >= 0 && tm[tm_head].expire <= basetime) {
		int h = tm_head;
		tmr_t *t = &tm[h];
		bool was_enabled = t->enabled;
		if (t->period == 0 || t->period == AT_NEVER) t->enabled = false;
		in_callback = true;
		cb_timer = h;
		cb_expire = t->expire;
		cb_modified = false;
		if (was_enabled) {
			switch (h) {
			case TM_SND50: break;       // the streams' update
			case TM_VBSTART: cb_vbstart(); break;
			case TM_VBEND: break;
			case TM_SCAN0: tm_adjust(TM_SCAN0, time_until_pos(0), 0, AT_NEVER); break;
			case TM_READY1: case TM_READY2: break;
			default: empty_event_queue(); break;
			}
		}
		if (!cb_modified) {
			if (h >= TM_SYNC) {
				tm_remove(h);
				t->used = false;
			} else {                    // schedule_next_period
				t->expire = t->period == AT_NEVER ? AT_NEVER : t->expire + t->period;
				tm_remove(h);
				tm_insert(h);
			}
		}
		in_callback = false;
		cb_timer = -1;
	}
}

static void rebase(void) {             // a second on: every time less 1e18
	epoch_s++;
	basetime -= AS_PER_SEC;
	z_local -= AS_PER_SEC;
	for (int i = 0; i < TM_COUNT; i++) if (tm[i].used && tm[i].expire != AT_NEVER) tm[i].expire -= AS_PER_SEC;
	vblank_start_time -= AS_PER_SEC;
}

static MD_HOT void timeslice(void) {
	if (basetime >= AS_PER_SEC) rebase();
	at_t he;
	while (basetime < (he = head_expire())) {
		at_t target = basetime + QUANTUM_AS;
		if (he < target) target = he;
		int64_t delta = target - z_local;
		if (delta >= Z_AS) {
			int cycles = div_z((uint64_t)delta >> Z_SHIFT);
			executing = true;
			int ran = z80_run(cycles);
			executing = false;
			z_total += (uint64_t)ran;
			z_local += (int64_t)ran * Z_AS;
			if (z_local < target) target = z_local > basetime ? z_local : basetime;
		}
		basetime = target;
	}
	execute_timers();
}

// ---------------------------------------------------------------------------

uint64_t md_cycles(void) { return z_total + (executing ? (uint64_t)z80_done() : 0); }
uint64_t md_time(void) {               // floor(the base time in cycles)
	at_t t = basetime;
	uint64_t s = epoch_s;
	while (t >= AS_PER_SEC) { t -= AS_PER_SEC; s++; }
	// floor(41 t / 1e13), t = hi 1e9 + lo
	uint64_t hi = (uint64_t)t / 1000000000u, lo = (uint64_t)t % 1000000000u;
	uint64_t x = 41 * hi, q = x / 10000u, r = x % 10000u;
	return s * MD_CLOCK + q + (r * 1000000000u + 41 * lo) / 10000000000000ull;
}

void md_init(const md_roms_t *r) {
	roms = r;
	memset(tm, 0, sizeof tm);
	tm_head = -1;
	epoch_s = 0;
	basetime = 0;
	z_local = 0;
	z_total = 0;
	executing = false;
	in_callback = false;
	cb_timer = -1;
	memset(&inq, 0, sizeof inq);
	irq_curstate = CLEAR_LINE;
	memset(md_bgram, 0, sizeof md_bgram);
	memset(md_fgram, 0, sizeof md_fgram);
	memset(md_spriteram, 0, sizeof md_spriteram);
	memset(md_ram, 0, sizeof md_ram);
	md_flip = md_scrollx = md_scrolly = 0;
	md_frames = 0;
	vblank_start_time = 0;
	palette_init();
	gfx_init();
	map_pages();

	// the sound manager's 50 Hz timer, made before the devices start
	tm_adjust(TM_SND50, SND50_AS, 0, SND50_AS);
	// device_start, in MAME's order: the Z80, the screen's timers, the two SN76489s
	z80_start();
	tm_adjust(TM_VBSTART, time_until_pos(VBSTART), 0, AT_NEVER);
	tm_adjust(TM_SCAN0, time_until_pos(0), 0, AT_NEVER);
	for (int c = 0; c < 2; c++) {
		memset(&md_psg[c], 0, sizeof md_psg[c]);
		md_psg[c].period[0] = md_psg[c].period[1] = md_psg[c].period[2] = 0x400;
		// (the volumes start at 0, loudest, as MAME's do: the board beeps
		// for the 23 ms until the game writes them, as MAME's does)
		tm_adjust(TM_READY1 + c, 0, 0, AT_NEVER);
	}
	// device_reset
	z80_reset();
}

void md_run_to(uint64_t until) {        // while md_time() < until
	uint64_t s;
	int64_t a;
	cycle_time(until, &s, &a);
	for (;;) {
		int64_t ds = (int64_t)(s - epoch_s);
		if (ds < 0 || (ds <= 1 && basetime >= a + ds * AS_PER_SEC)) break;
		timeslice();
	}
}

void md_frame(void) {
	frame_done = false;
	while (!frame_done) timeslice();
}
