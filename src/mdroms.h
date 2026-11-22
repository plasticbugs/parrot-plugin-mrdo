// mdroms.h -- where the ROMs go: MAME's "mrdo" set, each file known by its
// size and CRC-32, never by its name. Portable: the plugin and the Mac tests
// share it. (Donkey Kong's dkroms.h.)
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "md.h"

typedef struct {
    const char *name;                   // MAME's name, for messages
    uint32_t size, crc;
    uint8_t *place;                     // where its bytes go
} md_rom_file_t;

// the set's files the board needs (MAME's set also has j10--4.bin, a PROM
// for the timing, and the PAL u001_pal16r6cn.j2: neither is read, and
// neither need be there)
#define MD_ROM_FILES 13
#define MDROMS_ALL   ((1u << MD_ROM_FILES) - 1)
extern const md_rom_file_t md_rom_files[MD_ROM_FILES];

typedef struct {
    uint8_t maincpu[0x8000], gfx1[0x2000], gfx2[0x2000], gfx3[0x2000], proms[0x60];
} md_rom_store_t;
extern md_rom_store_t md_rom_store;

uint32_t md_crc32(uint32_t crc, const uint8_t *p, uint32_t n);
// which of the files still to find (not in found) has this size and CRC-32 (-1: none)
int mdroms_wanted(uint32_t size, uint32_t crc, uint32_t found);
bool mdroms_size_ok(uint32_t size);     // one of the files' sizes
// a file's bytes (size of them, its CRC-32 right) to its place
void mdroms_put(int i, const uint8_t *data);
// the board's ROMs, from the store
void mdroms_roms(md_roms_t *r);
