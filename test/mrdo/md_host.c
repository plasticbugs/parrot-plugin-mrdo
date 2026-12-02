// md_host.c -- the Mr. Do! board model on the Mac, for the tests against MAME.
//
//   md_host SETDIR [-frames N] [-script FILE] [-dump FILE] [-trace FILE]
//           [-pix FILE -pixevery N] [-psg FILE] [-prot FILE] [-dsw A B]
//
// SETDIR holds the set's files (setup.sh makes one under $TMPDIR). -dump
// writes the records mddump.lua writes in MAME; -trace the Z80's trace in
// the format trace.sh asks MAME's debugger for; -pix the board's pictures
// as MAME draws them; -psg every write to the two SN76489s, with its time;
// -prot each read of the protection. -dsw: the DIP switches, DSW1 and DSW2
// in hex as MAME's ports read them (MAME's defaults: df ff); compare.sh
// gives MAME the same through a cfg file.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md.h"
#include "z80.h"

static uint8_t maincpu[0x8000], gfx1[0x2000], gfx2[0x2000], gfx3[0x2000], proms[0x60];

static void load(const char *dir, const char *name, uint8_t *dst, size_t size) {
	char path[1024];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "rb");
	if (!f || fread(dst, 1, size, f) != size) { fprintf(stderr, "md_host: can't read %s\n", path); exit(1); }
	fclose(f);
}

static FILE *trace, *psg, *prot;

static void insn(void) {
	z80_regs_t r;
	z80_regs(&r);
	fprintf(trace, "@ %04X %04X %04X %04X %04X %04X %04X %04X %llu\n", r.pc, r.sp, r.af, r.bc, r.de, r.hl, r.ix, r.iy,
	        (unsigned long long)md_cycles());
}

static void on_psg(int chip, uint8_t data, uint64_t sec, int64_t atto) {
	fprintf(psg, "%d %02X %llu %lld\n", chip, data, (unsigned long long)sec, (long long)atto);
}

static void on_prot(uint16_t hl, uint8_t v) { fprintf(prot, "%u %04X %02X\n", md_frames, hl, v); }

// MAME's screen:pixels() in frame_done reads the bitmap it finished at
// the VBLANK before (the screen keeps two and has just swapped them)
static uint8_t fb[MD_H][MD_W], shown[MD_H][MD_W];
static void on_vblank(void) {
	memcpy(shown, fb, sizeof fb);
	md_render(fb);
}

int main(int argc, char **argv) {
	if (argc < 2) { fprintf(stderr, "usage: md_host SETDIR [options]\n"); return 2; }
	const char *dir = argv[1], *script = NULL, *dumpname = NULL, *pixname = NULL;
	int frames = 600, pixevery = 0;
	for (int i = 2; i < argc; i++) {
		if (!strcmp(argv[i], "-frames")) frames = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-script")) script = argv[++i];
		else if (!strcmp(argv[i], "-dump")) dumpname = argv[++i];
		else if (!strcmp(argv[i], "-trace")) trace = fopen(argv[++i], "w");
		else if (!strcmp(argv[i], "-pix")) pixname = argv[++i];
		else if (!strcmp(argv[i], "-pixevery")) pixevery = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-psg")) psg = fopen(argv[++i], "w");
		else if (!strcmp(argv[i], "-prot")) prot = fopen(argv[++i], "w");
		else if (!strcmp(argv[i], "-dsw") && i + 2 < argc) {
			md_in.dsw1 = (uint8_t)strtoul(argv[++i], NULL, 16);
			md_in.dsw2 = (uint8_t)strtoul(argv[++i], NULL, 16);
		}
		else { fprintf(stderr, "md_host: what is %s?\n", argv[i]); return 2; }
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
	md_roms_t roms = { maincpu, gfx1, gfx2, gfx3, proms };
	struct { int frame; char port[4]; int v; } ev[8192];
	int nev = 0;
	if (script) {
		FILE *f = fopen(script, "r");
		if (!f) { fprintf(stderr, "md_host: can't read %s\n", script); return 1; }
		char line[256];
		while (fgets(line, sizeof line, f) && nev < 8192)
			if (sscanf(line, "%d %3s %x", &ev[nev].frame, ev[nev].port, &ev[nev].v) == 3) nev++;
		fclose(f);
	}
	if (trace) z80_trace = insn;
	if (psg) md_on_psg = on_psg;
	if (prot) md_on_prot = on_prot;
	md_init(&roms);
	if (pixname) md_on_vblank = on_vblank;
	FILE *dump = dumpname ? fopen(dumpname, "wb") : NULL;
	FILE *pix = pixname ? fopen(pixname, "wb") : NULL;
	for (int n = 1; n <= frames; n++) {
		md_frame();
		for (int i = 0; i < nev; i++) {
			if (ev[i].frame != n) continue;
			if (!strcmp(ev[i].port, "p1")) md_in.p1 = (uint8_t)(~ev[i].v & 0x7f) | 0x80;
			if (!strcmp(ev[i].port, "p2")) md_in.p2 = (uint8_t)(~ev[i].v & 0xff);
			if (!strcmp(ev[i].port, "d1")) md_in.dsw1 = (uint8_t)ev[i].v;      // (DSW1 as it reads: 0xdb the rack test)
		}
		if (dump) {
			static uint8_t rec[8 + 0x1000 + 0x100 + 0x1000 + 32];
			uint8_t *p = rec;
			memcpy(p, "MDFR", 4); p += 4;
			uint32_t fn = (uint32_t)n; memcpy(p, &fn, 4); p += 4;
			memcpy(p, md_bgram, 0x800); p += 0x800;
			memcpy(p, md_fgram, 0x800); p += 0x800;
			memcpy(p, md_spriteram, 0x100); p += 0x100;
			memcpy(p, md_ram, 0x1000); p += 0x1000;
			z80_regs_t r;
			z80_regs(&r);
			uint16_t w[13] = { r.pc, r.sp, r.af, r.bc, r.de, r.hl, r.ix, r.iy, r.af2, r.bc2, r.de2, r.hl2, r.wz };
			memcpy(p, w, 26); p += 26;
			*p++ = r.r; *p++ = r.i; *p++ = r.im; *p++ = r.iff1; *p++ = r.iff2; *p++ = r.halt;
			fwrite(rec, 1, (size_t)(p - rec), dump);
		}
		if (pix && pixevery > 0 && n % pixevery == 0) {
			uint32_t fnum = (uint32_t)n;
			uint16_t wh[2] = { MD_W, MD_H };
			fwrite(&fnum, 4, 1, pix);
			fwrite(wh, 2, 2, pix);
			for (int y = 0; y < MD_H; y++)
				for (int x = 0; x < MD_W; x++) {
					uint32_t c = md_rgb[shown[y][x]];
					uint8_t px[4] = { (uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16), 0xff };   // B G R A
					fwrite(px, 1, 4, pix);
				}
		}
	}
	if (dump) fclose(dump);
	if (pix) fclose(pix);
	if (trace) fclose(trace);
	if (psg) fclose(psg);
	if (prot) fclose(prot);
	fprintf(stderr, "md_host: %d frames, %llu Z80 cycles\n", frames, (unsigned long long)md_cycles());
	return 0;
}
