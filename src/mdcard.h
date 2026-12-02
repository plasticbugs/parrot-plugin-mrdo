// mdcard.h -- the ROMs on the card, through fsro: MAME's mrdo.zip as it
// is, or its files loose, where the menu found it (NEEDS, firmware 1.11),
// or in /ARCADE, /MRDO or /MRDO.ZIP. Portable: the plugin and the Mac test
// (test/mrdo/card.sh, on disk images) share it. (Donkey Kong's dkcard.h.)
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
// The set from the plugin's need (cvplugin's NEEDS: /ARCADE/mrdo.zip):
// path and f as the menu found it (cvsd_need), that file first, then the
// other files in its folder (f left out by its first cluster), until all
// are found. path NULL (an older menu): dflt (CVPLUGIN_NEED0) and its
// folder if it's there, then MDCARD_HOME and MDCARD_ZIP as
// mdcard_load_roms has them. No ROM is taken twice. Returns mdroms' found
// bits.
uint32_t mdcard_load_need(fs_t *fs, const char *path, const fs_file_t *f, const char *dflt, uint8_t *buf, uint32_t max,
                          void (*tick)(void));
// after either: the files not found that were there under their own names, but
// not as MAME's set has them (another version, a bad dump): mdroms' bits
uint32_t mdcard_wrong(void);
