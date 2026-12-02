// mrdo_dips.h -- made by tools/mkdips.py from MAME 0.288's mrdo (Mr. Do!); don't edit.
// Its ports: 0 DSW1, 1 DSW2.
// Command: tools/mkdips.py mrdo --title 'MR. DO!' --live -o src/mrdo_dips.h
#pragma once
#include "dips/dips.h"

static const dips_switch_t mrdo_dips_sw[] = {
    {"DIFFICULTY", 0, 0x03, 0, 4},   // DSW1 Difficulty
    {"SPECIAL", 0, 0x08, 4, 2},   // DSW1 Special
    {"EXTRA", 0, 0x10, 6, 2},   // DSW1 Extra
    {"LIVES", 0, 0xc0, 8, 4},   // DSW1 Lives
    {"COIN A", 1, 0xf0, 12, 11},   // DSW2 Coin A
};

static const dips_option_t mrdo_dips_opt[] = {
    {0x03, DIPS_ALWAYS, 0, 0, "EASY"},
    {0x02, DIPS_ALWAYS, 0, 0, "MEDIUM"},
    {0x01, DIPS_ALWAYS, 0, 0, "HARD"},
    {0x00, DIPS_ALWAYS, 0, 0, "HARDEST"},
    {0x08, DIPS_ALWAYS, 0, 0, "EASY"},
    {0x00, DIPS_ALWAYS, 0, 0, "HARD"},
    {0x10, DIPS_ALWAYS, 0, 0, "EASY"},
    {0x00, DIPS_ALWAYS, 0, 0, "HARD"},
    {0x00, DIPS_ALWAYS, 0, 0, "2"},
    {0xc0, DIPS_ALWAYS, 0, 0, "3"},
    {0x80, DIPS_ALWAYS, 0, 0, "4"},
    {0x40, DIPS_ALWAYS, 0, 0, "5"},
    {0x60, DIPS_ALWAYS, 0, 0, "4 COINS/1 CREDIT"},
    {0x80, DIPS_ALWAYS, 0, 0, "3 COINS/1 CREDIT"},
    {0xa0, DIPS_ALWAYS, 0, 0, "2 COINS/1 CREDIT"},
    {0x70, DIPS_ALWAYS, 0, 0, "3 COINS/2 CREDITS"},
    {0xf0, DIPS_ALWAYS, 0, 0, "1 COIN/1 CREDIT"},
    {0x90, DIPS_ALWAYS, 0, 0, "2 COINS/3 CREDITS"},
    {0xe0, DIPS_ALWAYS, 0, 0, "1 COIN/2 CREDITS"},
    {0xd0, DIPS_ALWAYS, 0, 0, "1 COIN/3 CREDITS"},
    {0xc0, DIPS_ALWAYS, 0, 0, "1 COIN/4 CREDITS"},
    {0xb0, DIPS_ALWAYS, 0, 0, "1 COIN/5 CREDITS"},
    {0x00, DIPS_ALWAYS, 0, 0, "FREE PLAY"},
};

static const dips_game_t mrdo_dips = {
    "MR. DO!", "mrdo", 2, 5, DIPS_LIVE,
    {0xdf, 0xff},
    {0xdb, 0xf0},
    mrdo_dips_sw, mrdo_dips_opt,
};
