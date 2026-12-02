// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Parrot Cart
//
// Mr. Do! -- Universal's 1982 arcade game on the ColecoVision. The cart runs
// the arcade board (md.c: MAME 0.288's emulation of the Z80, the
// protection and the two SN76489s' registers, with MAME's scheduler) from
// the user's ROMs on the card, and sends the picture and the sound to the
// console as the frame kernel's lists (mdcv.c, mdsnd.c). RESET goes back
// to the menu.
//
//   core 1  serves the kernel and a list a TV frame (cvframes.c)
//   core 0  this loop: a list at a time (mdrun.c), the board run for the
//           list's time, the changes to the picture of its last VBLANK and
//           the whole sound chip, handed to core 1 as soon as it takes it
//
// Each list runs the board for just the list's time (16.69 ms), so the game
// keeps the arcade's speed whatever the pictures cost. A list that isn't
// ready when the console wants it makes the console run the last one again
// and puts the game a list behind; the note counts those.
//
// The ROMs (MAME's "mrdo" set) are read from the file the menu found for
// the plugin's need (NEEDS /ARCADE/mrdo.zip, firmware 1.11) and the rest of
// its folder, or under an older menu from /ARCADE, the card's /MRDO folder
// or /MRDO.ZIP, loose or zipped, each known by its size and CRC-32.
//
// Controls (mdpad.h): the joystick or a USB pad's d-pad or left stick, as
// the arcade's 4-way stick in MAME; either fire button or a pad's face
// button throws the ball; keypad * or #, or -, is a coin; keypad 1 or + one
// player, keypad 2 two players.
#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"

#include "cvdiag.h"
#include "cvframes.h"
#include "cvinput.h"
#include "cvsd.h"
#include "cvusb.h"
#include "gbkernel.h"
#include "handoff.h"
#include "mdcard.h"
#include "mdcv.h"
#include "mdpad.h"
#include "mdrun.h"
#include "vdp.h"

#if defined(PICO_ON_DEVICE) && PICO_ON_DEVICE
#include "hardware/watchdog.h"
#define WATCHDOG_MS 4000                // a hang reboots into the menu
#define watchdog_start() watchdog_enable(WATCHDOG_MS, true)
#define watchdog_feed() watchdog_update()
#else                                   // (the Mac's tests)
#define watchdog_start() ((void)0)
#define watchdog_feed() ((void)0)
#endif

#define OPEN_US     20000               // serve the console this long before the card's (blocking) start
#define NOTE_US     1000000             // the menu's note is brought up to date this often
#define GAME        "Mr. Do!"           // in the menu's notes
#define TAG         "MD"

static mdcv_t enc;
static mdrun_t run;
static mdpad_t pad;
static md_roms_t roms;
static uint8_t list[MDCV_LIST_MAX];
static size_t list_len;
static bool list_pending;               // built, not published yet
static uint32_t seen_frames;
static uint8_t *scratch;                // mdcv's room before the game: a message's canvas, the card's reads
static size_t scratch_n;

#define CANVAS (*(canvas_t *)(void *)scratch)

// ---- the console ---------------------------------------------------------------------
static void tasks(void) {
    cvf_task(time_us_32());
    cvusb_task();
    watchdog_feed();
}

static void publish(void) {
    if (list_pending && cvf_publish(list, list_len)) list_pending = false;
}

// TV frames the console has started since the last call (0: none yet, or
// the last list isn't out): for the messages' lists, a TV frame each
static uint32_t new_frames(void) {
    tasks();
    publish();
    if (list_pending) return 0;
    uint32_t f = cvf_frames(), n = f - seen_frames;
    seen_frames = f;
    return n;
}

// a message's list: its picture, the sound chip quiet
static void send(void) {
    uint8_t psg[MDSND_BYTES];
    mdcv_psg(&enc, psg, mdsnd_quiet(&run.snd, psg));
    list_len = mdcv_tv_frame(&enc, list);
    list_pending = true;
    publish();
}

// ---- messages ------------------------------------------------------------------------
static void center(int y, const char *s, uint8_t color, int scale) {
    int w = (int)strlen(s) * 8 * scale;
    canvas_text(&CANVAS, w < VDP_W ? (VDP_W - w) / 2 : 0, y, s, color, scale);
}

// a title, then up to four lines (32 characters each at most)
static void message(const char *head, const char *const *lines) {
    canvas_init(&CANVAS);
    center(32, "MR. DO!", C_LRED, 3);
    if (head) center(80, head, C_WHITE, 1);
    for (int i = 0; i < 4 && lines && lines[i]; i++) center(100 + 12 * i, lines[i], C_GRAY, 1);
    center(176, "RESET: BACK TO THE MENU", C_LBLUE, 1);
    mdcv_canvas(&enc, &CANVAS.px[0][0]);
}

// serve the console, a list a frame, for us microseconds (forever: 0)
static void serve_for(uint32_t us) {
    uint32_t t0 = time_us_32();
    while (!us || time_us_32() - t0 < us)
        if (new_frames()) send();
}

static void __attribute__((noreturn)) fail(const char *const *lines, const char *menu_note) {
    message("IT CAN'T START", lines);
    cvf_note(menu_note);
    serve_for(0);
    for (;;) tight_loop_contents();
}

static void __attribute__((noreturn)) fail1(const char *why, const char *menu_note) {
    const char *lines[] = {why, NULL};
    fail(lines, menu_note);
}

// between a file's sectors: the console keeps its picture
static void card_tick(void) {
    if (new_frames()) send();
}

static void upper(char *s) {
    for (; *s; s++)
        if (*s >= 'a' && *s <= 'z') *s = (char)(*s - 'a' + 'A');
}

// The ROMs not all found: which are missing, and which were there under
// their own names but aren't MAME's (another version, a bad dump). menu:
// the set was the one the menu found, which then asks for another
static void __attribute__((noreturn)) roms_missing(uint32_t found, bool menu) {
    uint32_t wrong = mdcard_wrong();
    int missing = 0;
    const char *first = "";
    for (int i = 0; i < MD_ROM_FILES; i++)
        if (!(found & 1u << i) && !missing++) first = md_rom_files[i].name;
    static char l3[40], l4[40], note[48];
    if (!found && !wrong) snprintf(l3, sizeof l3, "NONE OF ITS %d FILES IS THERE", MD_ROM_FILES);
    else snprintf(l3, sizeof l3, "%d OF %d MISSING: %.14s", missing, MD_ROM_FILES, first);
    l4[0] = 0;
    for (int i = 0; i < MD_ROM_FILES; i++)
        if (wrong & 1u << i) {
            snprintf(l4, sizeof l4, "%.14s ISN'T MAME'S", md_rom_files[i].name);
            snprintf(note, sizeof note, GAME ": wrong ROM %.14s", md_rom_files[i].name);
            break;
        }
    if (!l4[0]) snprintf(note, sizeof note, GAME ": %d of %d ROMs missing", missing, MD_ROM_FILES);
    upper(l3);
    upper(l4);
    const char *put[] = {"PUT MAME'S MRDO.ZIP", "IN /ARCADE ON THE CARD", l3, l4[0] ? l4 : NULL};
    const char *again[] = {"THAT ISN'T MR. DO!'S SET", "PICK IT AGAIN NEXT TIME", l3, l4[0] ? l4 : NULL};
    if (menu) cvsd_need_bad(0);
    fail(menu ? again : put, note);
}

// ---- the game ------------------------------------------------------------------------
static uint32_t published, frames_at_start, us_max, pics_at_note;

// one list: the controls, the board for the list's time, the list made,
// then handed over as soon as core 1 takes it
static void game_list(void) {
    uint32_t t0 = time_us_32();
    uint8_t joy, fire, lines;
    cvf_input(&joy, &fire, &lines);
    uint32_t dirs = 0, buttons = 0;
    gamepad_t g;
    if (cvusb_pad(0, &g)) {
        dirs = cvusb_pad_dirs(&g);
        buttons = g.buttons;
    }
    mdpad_frame(&pad, joy, fire, cvin_decode_key(lines), dirs, buttons, &md_in.p1, &md_in.p2);
    list_len = mdrun_list(&run, list);
    uint32_t us = time_us_32() - t0;
    if (us > us_max) us_max = us;
    // taken at once: the console already has the last one, so the next is
    // made with none waiting, and draws fewer tiles (mdrun.h)
    run.behind = cvf_publish(list, list_len);
    if (!run.behind)
        while (!cvf_publish(list, list_len)) tasks();
    published++;
    tasks();
}

// the menu's bottom line, should RESET come: pictures a second, lists the
// console ran again for want of a new one (since the start), the slowest
// list this second, and the bus loop's refused addresses
static void update_note(void) {
    static uint32_t t_last;
    uint32_t t = time_us_32();
    if (t - t_last < NOTE_US) return;
    int32_t again = (int32_t)(cvf_frames() - frames_at_start) - (int32_t)(published - 1);
    if (again < 0) again = 0;
    unsigned per_s = MIN(run.pictures - pics_at_note, 99u), ms = MIN(us_max / 1000, 99u), tenths = us_max / 100 % 10;
    uint32_t unsel, early, unhdr;
    cvf_bus_counts(&unsel, &early, &unhdr);
    char n[48];
    snprintf(n, sizeof n, TAG " %u/s %ldL %u.%ums s%u h%u", per_s, (long)MIN(again, 9999), ms, tenths,
             (unsigned)MIN(unsel, 999u), (unsigned)MIN(unhdr, 999u));
    cvf_note(n);
    t_last = t;
    pics_at_note = run.pictures;
    us_max = 0;
}

int main(void) {
    static const cvf_config_t cfg = {gbkernel_bin, GBKERNEL_BIN_LEN, handoff_bin, HANDOFF_BIN_LEN};
    cvf_start(&cfg);
    cvd_start();
    cvd_stage(1);
    cvusb_start();                      // after the kernel's start: a host, for pads on the hub
    mdcv_init(&enc);
    mdsnd_init(&run.snd);
    scratch = mdcv_scratch(&scratch_n);
    const char *looking[] = {"ON THE CARD", NULL};
    message("LOOKING FOR THE ROMS", looking);
    serve_for(OPEN_US);

    if (!cvsd_card_in() || !cvsd_init())
        fail1(cvsd_card_in() ? "THE CARD DIDN'T ANSWER" : "NO CARD IN THE SLOT", GAME ": no card");
    // the card's state and reads in the scratch too (no message is drawn
    // until they are done with: fail() draws over them)
    fs_t *fs = (fs_t *)(void *)scratch;
    size_t fs_room = (sizeof(fs_t) + 7) & ~(size_t)7;
    if (fs_mount(fs, cvsd_read) != FS_OK) fail1("NO FAT OR EXFAT ON THE CARD", GAME ": the card didn't mount");
    cvd_stage(2);
    watchdog_start();
    fs_file_t need;
    const char *need_path = cvsd_need(0, &need);    // where the menu found the set (NULL: an older menu)
    uint32_t found = mdcard_load_need(fs, need_path, &need, CVPLUGIN_NEED0, scratch + fs_room,
                                      (uint32_t)(scratch_n - fs_room), card_tick);
    cvd_stage(3);
    if (found != MDROMS_ALL) roms_missing(found, need_path != NULL);
    mdroms_roms(&roms);
    md_init(&roms);
    md_in.p1 = md_in.p2 = 0xff;
    mdcv_prepare();
    mdrun_start(&run, &enc);
    cvd_stage(4);
    cvf_note(GAME);

    while (list_pending) tasks(), publish();          // the last message's list out first
    frames_at_start = cvf_frames();
    for (;;) {
        game_list();
        update_note();
    }
}
