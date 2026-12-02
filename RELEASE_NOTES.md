0.1.7-dips (a test build, not a release):

- Keypad 3, or a USB pad's Home button, opens the game's settings: difficulty, Special, Extra, lives and the price of a game, as the arcade's DIP switches. The game doesn't start again: it takes a change as it runs, and new lives from the next game on. They're kept in `mrdo.dip` next to the set, which cart firmware 1.14 and later makes. With older firmware a change lasts until you switch the cart off.
- lib/dips from the kit's 8e28ceb.

Changes since 0.1.3:

- Your MAME set can go anywhere on the card now. With cart firmware 1.11 or later, the cart looks for `/ARCADE/mrdo.zip`, and if it isn't there it asks you to pick the set once and remembers where it is. With older firmware it looks only in `/ARCADE`, `/MRDO` and `/MRDO.ZIP`.
- More USB pads work: Xbox 360, Xbox One and Series pads, and the Logitech F310 in either mode. Pads that showed up but never sent their buttons work now too. The Xbox pad support is ported from OGX-Mini (MIT).
- Fixes the full-screen flashes and most of the stray lines on consoles without the Super Game Module.

Source: https://github.com/plasticbugs/parrot-plugin-mrdo/tree/v0.1.6
