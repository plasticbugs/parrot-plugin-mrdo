// mdroms.c -- see mdroms.h. The sizes and CRC-32s are MAME 0.288's
// (mrdo.cpp's mrdo).
#include "mdroms.h"

#include <string.h>

md_rom_store_t md_rom_store;

#define S md_rom_store
const md_rom_file_t md_rom_files[MD_ROM_FILES] = {
    {"a4-01.bin", 0x2000, 0x03dcfba2u, S.maincpu},
    {"c4-02.bin", 0x2000, 0x0ecdd39cu, S.maincpu + 0x2000},
    {"e4-03.bin", 0x2000, 0x358f5dc2u, S.maincpu + 0x4000},
    {"f4-04.bin", 0x2000, 0xf4190cfcu, S.maincpu + 0x6000},
    {"s8-09.bin", 0x1000, 0xaa80c5b6u, S.gfx1},
    {"u8-10.bin", 0x1000, 0xd20ec85bu, S.gfx1 + 0x1000},
    {"r8-08.bin", 0x1000, 0xdbdc9ffau, S.gfx2},
    {"n8-07.bin", 0x1000, 0x4b9973dbu, S.gfx2 + 0x1000},
    {"h5-05.bin", 0x1000, 0xe1218cc5u, S.gfx3},
    {"k5-06.bin", 0x1000, 0xb1f68b04u, S.gfx3 + 0x1000},
    {"u02--2.bin", 0x0020, 0x238a65d7u, S.proms},
    {"t02--3.bin", 0x0020, 0xae263dc0u, S.proms + 0x20},
    {"f10--1.bin", 0x0020, 0x16ee4ca2u, S.proms + 0x40},
};
#undef S

uint32_t md_crc32(uint32_t crc, const uint8_t *p, uint32_t n) {
    static const uint32_t t[16] = {0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4,
                                   0x4db26158, 0x5005713c, 0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c,
                                   0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ t[crc & 15];
        crc = (crc >> 4) ^ t[crc & 15];
    }
    return ~crc;
}

int mdroms_wanted(uint32_t size, uint32_t crc, uint32_t found) {
    for (int i = 0; i < MD_ROM_FILES; i++)
        if (md_rom_files[i].size == size && md_rom_files[i].crc == crc && !(found & 1u << i)) return i;
    return -1;
}

bool mdroms_size_ok(uint32_t size) {
    for (int i = 0; i < MD_ROM_FILES; i++)
        if (md_rom_files[i].size == size) return true;
    return false;
}

void mdroms_put(int i, const uint8_t *data) { memcpy(md_rom_files[i].place, data, md_rom_files[i].size); }

void mdroms_roms(md_roms_t *r) {
    r->maincpu = md_rom_store.maincpu;
    r->gfx1 = md_rom_store.gfx1;
    r->gfx2 = md_rom_store.gfx2;
    r->gfx3 = md_rom_store.gfx3;
    r->proms = md_rom_store.proms;
}
