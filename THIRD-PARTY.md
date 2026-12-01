# What in this repository came from elsewhere

The plugin's code is BSD-3-Clause (`LICENSE`). The plugin template it
started from (its build files, `lib/`, `test/`, `tools/`, `docs/` and
workflows) and the copy of the cart's SDK in `sdk/` are by the Parrot Cart
contributors, under the MIT license below. These parts came from other
projects and keep their original licenses:

| Where | What | License |
|---|---|---|
| `sdk/firmware/revc/sdk/tinyusb/` | [TinyUSB](https://github.com/hathach/tinyusb) (Ha Thach and contributors), with the cart's fixes, listed in its `VENDORED.md` | MIT (`sdk/firmware/revc/sdk/tinyusb/LICENSE`) |
| `sdk/firmware/revc/sdk/xinput.c`, `xinput.h` and the Xbox pads' driver in `cvpad.c` | ported from [OGX-Mini](https://github.com/wiredopposite/OGX-Mini)'s wired host drivers (Copyright (c) 2024 wiredOpposite, (c) 2024 OpenStickCommunity, (c) 2021 Jason Skuby, (c) 2020 Ryan Wendland), in C | MIT (in `xinput.c`) |
| `sdk/firmware/revc/midihello/tinyusb_fix/hub.c` | TinyUSB 0.18's hub driver with one fix (used only when a plugin builds against the pico-sdk's TinyUSB) | MIT (its header) |
| `sim/third_party/rtmidi/` | [RtMidi](https://github.com/thestk/rtmidi) 6.1.0 (Gary P. Scavone and contributors), unchanged, listed in its `VENDORED.md`: the simulator's MIDI ports | MIT-style (`sim/third_party/rtmidi/LICENSE`) |
| `lua/vendor/lua-5.4.8/` | [Lua](https://www.lua.org) 5.4.8 (Roberto Ierusalimschy, Luiz Henrique de Figueiredo and Waldemar Celes, PUC-Rio), with two lines of `luaconf.h` changed, listed in its `VENDORED.md`: the Lua plugin's language | MIT (`lua/vendor/lua-5.4.8/LICENSE`) |
| `cmake/pico_sdk_import.cmake` | from the [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk) | BSD 3-Clause |
| `tools/licenses/GPL-2.0.txt`, `GPL-3.0.txt`, `LGPL-2.1.txt` | the GNU licenses, as the [Free Software Foundation](https://www.gnu.org/licenses/) publishes them | verbatim copies, as each text allows |
| `tools/licenses/Apache-2.0.txt` | the Apache License 2.0, as the [Apache Software Foundation](https://www.apache.org/licenses/) publishes it | verbatim copy |

A built plugin also contains the Raspberry Pi Pico SDK's runtime (BSD
3-Clause) and, if it uses USB, TinyUSB (MIT). Say so in your plugin's
credits (`docs/release-checklist.md`). A plugin written in Lua (`docs/lua.md`)
also contains Lua (MIT).

The 8x8 screen font's letter shapes come from the 1982 arcade game Mr. Do!

## MAME

The emulation in `src/` is a port of MAME's code to C, and the tests in
`test/mrdo/` check it against MAME. That code is under the BSD 3-Clause
license, the same as the rest of the plugin (`LICENSE`). It comes from MAME 0.288
(<https://github.com/mamedev/mame>, tag `mame0288`), and these are its
copyright holders.

| Here | From MAME | Copyright holders |
|---|---|---|
| `src/md.c`: the memory map, the inputs, the protection read, the palette, the tiles and sprites | `src/mame/universal/mrdo.cpp`, `mrdo_v.cpp` | Nicola Salmoria |
| `src/md.c`: the two sound chips' registers and their READY timer | `src/devices/sound/sn76496.cpp` | Nicola Salmoria |
| `src/md.c`: the scheduler's timeslices, the timers, VBLANK, the layers' scroll | `src/emu/schedule.cpp`, `diexec.cpp`, `screen.cpp`, `sound.cpp`, `tilemap.cpp` | Aaron Giles |
| `src/z80.c`, `src/z80.h`, `src/z80_ops.h` (made by `tools/z80gen.py` from MAME's `z80.lst`) | `src/devices/cpu/z80/z80.cpp`, `z80.h`, `z80.lst`, `z80make.py` | Juergen Buchmueller, Andrei I. Holub |
| `test/mrdo/sndsim.c`: the SN76489's counters and volume table | `src/devices/sound/sn76496.cpp` | Nicola Salmoria |

The zip reader in `src/swzip.c` comes from the cart's Star Wars plugin. It
follows RFC 1951 and the method of zlib's `contrib/puff` by Mark Adler
(zlib license), and was written afresh.

No code from other emulators or ports is in this repository. In
particular nothing here comes from pico-galagino or any other GPL project,
so the plugin as a whole is BSD 3-Clause.

Mr. Do! is a trademark of its owner. This plugin isn't made or approved
by them. The game's ROMs aren't in this repository. Each user supplies
their own.

## The plugin template's license

```
MIT License

Copyright (c) 2026 Parrot Cart contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
