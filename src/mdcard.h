// mdcard.h -- the ROMs on the card, through fsro: loose or zipped in /MRDO
// (MAME's mrdo.zip, as it is), or /MRDO.ZIP. Portable: the plugin and the
// Mac test (test/mrdo/card.sh, on disk images) share it. (Donkey Kong's
// dkcard.h.)
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "../sdplayer/fsro.h"
#include "mdroms.h"

#define MDCARD_HOME "/MRDO"
#define MDCARD_ZIP  "/MRDO.ZIP"

// Every file in MDCARD_HOME, then MDCARD_ZIP, until all are found: each
// ROM to its place in md_rom_store. A zip is never read whole: its
// directory, then each wanted entry's packed bytes into buf and unpacked
// after them. buf: max bytes (the directory, and a packed ROM with the ROM
// after it, must fit); tick: called between sectors (the plugin serves the
// console), or NULL. Returns mdroms' found bits.
uint32_t mdcard_load_roms(fs_t *fs, uint8_t *buf, uint32_t max, void (*tick)(void));
// after it: the files not found that were there under their own names, but
// not as MAME's set has them (another version, a bad dump): mdroms' bits
uint32_t mdcard_wrong(void);
