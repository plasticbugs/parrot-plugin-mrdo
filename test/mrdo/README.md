# Mr. Do!: how it's tested

Everything below runs on a Mac, with MAME 0.288 headless. The scripts are in this folder. Each needs MAME's `mrdo` set, from `MD_ROMS` (`~/Downloads/mrdo` if that isn't set), and keeps its output in `$TMPDIR`.

| Test | What it shows |
|---|---|
| `compare.sh 3600 attract` | 3,600 frames of the attract mode on the plugin's emulation and on MAME. Both layers, sprite RAM, RAM and the Z80's registers match at every frame. All 28,744 sound chip writes match to the attosecond, and so do the 12 protection reads. Every 10th picture is identical. |
| `compare.sh 5400 game` | A coin, a start and round 1 played to the end, then the attract mode: 5,400 frames that match in the same way, with 69,928 sound chip writes and 20 protection reads. |
| `cart_host -fscript ... -dump` | The board run a list at a time, as the cart runs it, matches the board run a frame at a time: 5,400 of 5,400 frames. |
| `cart_host -check` | After every picture, each tile the plugin drew is MAME's tile shrunk by the same rules. None were wrong, in 3,582 pictures of the attract mode and 5,372 of the game. The 9 and 13 pictures finished in a second list aren't checked. |
| `soundcmp.sh` | The sound, below. |
| `armcount.sh` | What each list costs the cart, below. |
| `card.sh` | The plugin's `main.c` on the kit's models of the console and the card. The set goes loose in `/MRDO` on FAT32 and exFAT, zipped in `/MRDO`, and as `/MRDO.ZIP`, and each of those starts the game. With one file missing, or one file changed, the screen names it. The loose card's lists, played to the real kernel in MAME, show the same picture. |
| `MD_DSW="5e ef" compare.sh 5400 game` | The same with the DIP switches changed (5 lives, medium, 1 coin 2 credits): the model gets them with `-dsw`, and MAME through a cfg file, as if set in its menu. All 5,400 frames, the 64,974 sound chip writes and the 16 protection reads match. |
| `test/run.sh mr-do-dips` (with `MRDO_ZIP`) | The settings page (keypad 3) on the console's model, with `mrdo.dip` as cart firmware 1.14 makes it: lives set to 5 in the attract mode, the file written, and the next game has 5 lives, with no restart. The same card again: 5 lives from the start. A card with no file: none made, and 3 lives. With no file, as under an older menu: 5 lives all the same, no file, and the page says so. |
| `test/run.sh mr-do mr-do-usb`, `sim/test.sh mr-do mr-do-usb` | The kit's tests. With no ROMs on the card the plugin says so, keeps the sound quiet and keeps serving the console. MAME's ColecoVision shows the same picture as the model. |

## The picture

| | Attract mode, 3,600 lists | Game, 5,398 lists |
|---|---|---|
| Pictures | 3,591 (59.8 a second) | 5,385 (59.8 a second) |
| Bytes a list | 630 on average, 1,972 at most | 603 on average, 1,996 at most |
| Longest list | 55,735 T of 59,736 | 55,736 T of 59,736 |
| Lists that left bytes for the next | 12 | 21 |
| ColecoVision sprites | 25,820, and 2,532 drawn into the picture for lack of room | 50,956, and 1,225 drawn into the picture |

A list is one TV frame of the console's time. A picture that changes too much at once finishes in the next list, and the list after that draws no new picture. That happened 9 times in the attract mode and 13 in the game. When the cart is behind, it draws at most 96 tiles a picture. With every other list made behind, the game still gets 5,364 pictures.

## The sound

`soundcmp.sh` records the scripted game from MAME's arcade machine. Then it makes the same game's sound in each of the ways below and measures how far each is from MAME's. The number is the log-spectral distance in dB, with each frame's bands floored 50 dB below its loudest. Lower is nearer. Square tones can't match MAME's sample for sample, so even the test's model of the arcade chips scores above zero.

| Way | At 24 kHz | At 5,992 Hz | List time it takes |
|---|---|---|---|
| The arcade's two chips, as the test models them (the floor) | 2.8 | 4.4 | |
| Tones: the three loudest of six on the console's chip (the plugin) | 5.1 | 5.7 | 1% (10 PSG bytes a list) |
| The same lists through the real kernel on MAME's ColecoVision | 5.3 | 5.9 | 1% |
| Samples: the arcade's sound at 5,992 Hz through three parked tones, as Donkey Kong does it | 12.6 | 7.0 | 56% |
| Mix: the two loudest tones as tones, the other four as samples on the third | 6.5 | 6.3 | 40% |

Tones are the nearest and the cheapest. The game's sound is all square tones and never uses noise, and the console's chip plays square tones itself, at the arcade's pitch. Samples at 5,992 a second lose the tones' harmonics above 3 kHz, and they would take more than half of each list's time, which the picture needs.

Loudness, measured with the kit's `tools/wavlevel.py` (rms over the seconds with sound):

| Recording | rms |
|---|---|
| The arcade game in MAME | -21.2 dBFS |
| The plugin's lists through the real kernel in MAME | -22.0 dBFS |
| Four ColecoVision cartridges in MAME | -20.5 to -23.9 dBFS |
| Coleco's Mr. Do! cartridge | -23.9 dBFS |

The board's levels go down three steps of 2 dB. The game's tones spend 99% of their time between levels 0 and 8, and those keep their balance exactly. Levels 9 to 14 share what's left above silence.

## The cost on the cart

A list has 16.69 ms, 2.50 million cycles at 150 MHz, and core 0 has it to itself. `armcount.sh` builds the emulation, the picture and the sound for the Cortex-M33 with the plugin's flags, and counts what each list of the scripted game costs on Unicorn. The cycles are book figures, so the bus that core 1 shares isn't in them.

| | Time a list | Share of the list's 16.69 ms |
|---|---|---|
| On average, 5,398 lists | 7.0 ms | 42% |
| The heaviest second (lists 5,341 to 5,400, the attract mode) | 10.3 ms | 62% |
| 99 lists in 100 | 11.5 ms or less | 69% |
| The worst, list 2,394 | 23.5 ms | 141% |

The Z80 takes 67% of the time, the picture about 30% and the sound 0.2%. Core 0's stack goes 2,432 bytes deep, of its 4,096.

Fourteen lists take longer than their time. They come two or three at a time, every other list, when the whole screen changes. That happens as the game starts, when round 1's dirt changes color for a letter monster and back, when the round ends, and when the game is over. The plugin makes each list as soon as the last one is published, and the cart holds one published list while the console runs another, so a slow list uses the time the quick ones before it left over. Counted that way, only the very first list is late, and the console shows the screen before it for one more frame. No other list makes the console wait.
