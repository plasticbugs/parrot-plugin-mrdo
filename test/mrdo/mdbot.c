// mdbot.c -- finds a game for compare.sh: inputs that clear Mr. Do!'s first
// round, searched for on the board model (md.c is MAME-exact, so the same
// inputs do the same in MAME).
//
//   mdbot SETDIR [seed] > game.txt
//
// A coin and start, then random moves a stretch at a time: each stretch is
// tried a number of ways from the start of the game, and the one kept that
// loses no life and scores most (the player's block at E097: +0 lives,
// +1..3 the score, +4 the round, +0B the cherries left). It stops when the
// round is 2, and prints the script ('FRAME PORT MASK', as mdscript.py).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md.h"

static uint8_t maincpu[0x8000], gfx1[0x2000], gfx2[0x2000], gfx3[0x2000], proms[0x60];
static md_roms_t roms = { maincpu, gfx1, gfx2, gfx3, proms };

static void load(const char *dir, const char *name, uint8_t *dst, size_t size) {
	char path[1024];
	snprintf(path, sizeof path, "%s/%s", dir, name);
	FILE *f = fopen(path, "rb");
	if (!f || fread(dst, 1, size, f) != size) { fprintf(stderr, "mdbot: can't read %s\n", path); exit(1); }
	fclose(f);
}

typedef struct { int frame; int port; int v; } ev_t;     // port 1: P1, 2: P2
#define EV_MAX 20000
static ev_t best[EV_MAX], trial[EV_MAX];
static int nbest;

typedef struct { int lives, round, score, cherries, frame; bool over; } res_t;

static int bcd(int v) { return (v >> 4) * 10 + (v & 15); }

// the board from power on with these inputs, to frame `end`
static res_t run(const ev_t *ev, int n, int end) {
	md_init(&roms);
	md_in.p1 = 0xff; md_in.p2 = 0xff;
	int k = 0;
	res_t r = { 0 };
	int lives0 = -1;
	for (int f = 1; f <= end; f++) {
		md_frame();
		while (k < n && ev[k].frame == f) {
			if (ev[k].port == 1) md_in.p1 = (uint8_t)(~ev[k].v & 0x7f) | 0x80;
			else md_in.p2 = (uint8_t)~ev[k].v;
			k++;
		}
		uint8_t lives = md_ram[0x97], round = md_ram[0x9b];
		if (f > 400) {
			if (lives0 < 0) lives0 = lives;
			if (lives < lives0) { r.over = true; r.frame = f; break; }     // a life lost
			if (bcd(round) >= 2) { r.round = 2; r.frame = f; break; }
		}
	}
	r.lives = md_ram[0x97];
	if (!r.round) r.round = bcd(md_ram[0x9b]);
	r.score = bcd(md_ram[0x98]) * 10000 + bcd(md_ram[0x99]) * 100 + bcd(md_ram[0x9a]);
	r.cherries = md_ram[0xa2];
	if (!r.frame) r.frame = end;
	return r;
}

int main(int argc, char **argv) {
	if (argc < 2) { fprintf(stderr, "usage: mdbot SETDIR [seed]\n"); return 2; }
	const char *dir = argv[1];
	srand(argc > 2 ? (unsigned)atoi(argv[2]) : 1);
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
	// a coin (6 frames down), start 1 (6 frames)
	ev_t start[] = { { 60, 2, 0x40 }, { 66, 2, 0 }, { 120, 1, 0x20 }, { 126, 1, 0 } };
	nbest = 4;
	memcpy(best, start, sizeof start);
	int at = 300;                       // where the stretches start
	const int STRETCH = 90, AHEAD = 45, TRIES = 24;
	res_t cur = run(best, nbest, at);
	while (at < 40000) {
		res_t keep = { 0 };
		int keep_n = -1, keep_end = 0;
		static ev_t keep_ev[EV_MAX];
		for (int t = 0; t < TRIES; t++) {
			memcpy(trial, best, (size_t)nbest * sizeof *trial);
			int n = nbest, f = at;
			while (f < at + STRETCH && n < EV_MAX - 4) {
				int dir = 1 << (rand() % 4);
				int len = 6 + rand() % 40;
				bool fire = rand() % 3 == 0;
				trial[n++] = (ev_t){ f, 1, dir | (fire ? 0x10 : 0) };
				if (fire) trial[n++] = (ev_t){ f + 2, 1, dir };
				f += len;
			}
			res_t r = run(trial, n, f + AHEAD);
			if (r.round == 2) {         // done: the stretch's inputs to the round's end
				memcpy(best, trial, (size_t)n * sizeof *best);
				nbest = n;
				cur = r;
				goto done;
			}
			// no life lost beats a life lost; then the score, then the cherries eaten
			bool better = keep_n < 0 || (keep.over && !r.over) ||
			              (keep.over == r.over && (r.score > keep.score ||
			                                       (r.score == keep.score && r.cherries < keep.cherries)));
			if (better) { keep = r; keep_n = n; keep_end = f; memcpy(keep_ev, trial, (size_t)n * sizeof *keep_ev); }
		}
		memcpy(best, keep_ev, (size_t)keep_n * sizeof *best);
		nbest = keep_n;
		at = keep_end;                  // the next stretch starts where this one's last move ends
		cur = keep;
		fprintf(stderr, "mdbot: frame %d score %d cherries %d lives %d%s\n", at, cur.score, cur.cherries, cur.lives,
		        cur.over ? " (a life lost)" : "");
	}
	fprintf(stderr, "mdbot: no round cleared\n");
	return 1;
done:
	fprintf(stderr, "mdbot: round 2 at frame %d, score %d, lives %d\n", cur.frame, cur.score, cur.lives);
	printf("# mdbot's game: round 1 cleared at frame %d (score %d), then the attract mode's inputs (none)\n", cur.frame,
	       cur.score);
	for (int i = 0; i < nbest; i++)
		printf("%d %s %02X\n", best[i].frame, best[i].port == 1 ? "p1" : "p2", best[i].v);
	printf("%d p1 00\n", best[nbest - 1].frame + 30);
	return 0;
}
