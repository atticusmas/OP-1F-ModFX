# ModFX for the OP-1 Field

![Lint's page on the OP-1 Field: a 1970s effects box with four sections, dust, phase, echo and spring, each with a nameplate in its knob's colour, under a legend of the four controls the knobs turn](docs/screens/lint.png)

![Chroma's page on the OP-1 Field: an optical bench with a brass lamp, a lens, a glass prism and a screen, the light leaving the prism in four spectral hues, under a legend of the four controls the knobs turn](docs/screens/chroma.png)

Lint and Chroma, two of the send effects from ModFX that Max Mockett made for the OP-XY, as effects for the teenage
engineering OP-1 Field, built with [Open Field](https://github.com/LaP0573/open-field). Each runs its OP-XY code
from ModFX v1.9.3 (Chroma's made faster, its output the same sample for sample), so it sounds as it does on the
OP-XY, and each shows its OP-XY screen in colour.

- **Lint:** a 1970s effects box after Finegear's Dust Collector, with two tape saturations, an optical phaser, a
  gritty echo and a three-spring tank, which run in any of six orders.
- **Chroma:** an ethereal stereo effects console after Hologram's Chroma Console, with four modules in a row and 22
  effects between them, each module running one of its own or none.

**Status:** version 1. Lint and Chroma play on an OP-1 Field running OS 1.7.3+1 with Open Field 0.31, and their CPU
is measured on the unit: Lint takes 43,000-58,000 cycles a block on average and Chroma 49,000-74,000, depending on
their settings.

## Installing

Lint and Chroma need Open Field on an OP-1 Field running OS 1.7.3 or 1.7.3+1. Open the
[install page](https://lap0573.github.io/open-field/), connect the OP-1 Field, press **+** and choose `lint.pack` or
`chroma.pack` from this repository, then confirm on the OP-1 Field with T1 and restart.

## Playing It

On a synth or drum sound, hold shift and press T3 and pick `lint` or `chroma` from the effect list, and T3 then shows
the effect's page. Either effect can also be the master effect.

- **The knobs:** the effect's first four controls, and with shift held the next four. The first four are the
  effect's own values on the OP-1 Field, so its LFOs and MIDI move them and a saved sound keeps them.
- **A click of any knob:** the page turns to the shift row, where the knobs turn the effect's four choices. With
  shift held there, the first knob turns the send level and the second picks a preset. Another click turns the page
  back.

Each sound keeps its own second page, shift row and send level, and so does the master.

| Effect | Knobs | With shift | Shift row | Presets |
| --- | --- | --- | --- | --- |
| Lint | dust, phase, echo, spring | tape 2, rate, time, tone | order, shape, loop, wobble | dusty, tank, slapback, swoosh, runaway, crushed |
| Chroma | charactr, movement, diffuse, texture | tilt, rate, time, drift | each module's effect | halo, aurora, mirage, tide, postcard, mosaic, static |

Every control does what it does on the OP-XY, and the
[ModFX README](https://github.com/mmockett/OP-XY-ModFX#readme) describes each one.

## The Sound

On the OP-XY these are send effects: a track sends some of its sound to the effect, and the effect's return is
added back at the mixer. On the OP-1 Field an effect sits on the sound itself, so the pack does what the OP-XY's
mixer did. The sound carries on as it was, and the effect's return is added to it at the send level (50 by default),
so a send level of 0 leaves the sound dry and 100 adds the full return.

The OP-1 Field runs an effect at 44.1 kHz in blocks of 64 frames, as the OP-XY does, so the effects run on the same
blocks at the same rate. A test in this repository plays every preset, every shift choice, every control's sweep, the
send level, switching off and on and the tape's tempo through both the OP-XY's way of calling the effect and the
pack's, and checks that the return and the output are the same for every sample. Chroma follows the OP-1 Field's
tempo and tape, as it followed the OP-XY's.

When an effect is switched off its tail rings out, as the OP-XY's sends do. Once the return has stayed below -90 dB
for a second, the pack stops running the effect until it is switched on again, which Open Field asks of every effect.

## The Screen

Each page is the OP-XY's screen, drawn by the effect's own screen code, in colour. The parts that the four knobs turn
at the moment are tinted in the knobs' own colours (dark blue, gold, grey and orange), with the part just turned
tinted most, and the legend at the top names the four controls with a bar for each one's value.

Lint is a warm chassis in cream and brass, with each section's nameplate in its knob's colour, an amber lamp, steel
springs, a brown tape and red patch cables. Chroma is an optical bench in cool steel on dark indigo, with a brass
lamp, an amber beam, a glass prism and its light leaving the prism in four spectral hues.

## Building

The build needs an [Open Field](https://github.com/LaP0573/open-field) checkout with open-xy cloned inside it and its
toolchain fetched (Open Field's `docs/build.md`). From this repository:

    python3 tools/build.py --effect lint --open-field <open-field checkout> --out build/lint
    python3 tools/build.py --effect chroma --open-field <open-field checkout> --out build/chroma

`tests/run.sh <open-field checkout>` builds and runs the tests in Docker: the comparison with the OP-XY's way of
calling each effect, and each page's screens, which it writes to `build/shots`. `tools/compare_code.py` compares the
effect's own machine code in a pack with an OP-XY build of the same effect.

## Licence

MIT. Lint and Chroma's own code in `lint/src` and `chroma/src` is ModFX v1.9.3's under its MIT licence: Lint's
unchanged; Chroma's with `fx.cpp` and `core.h` made faster and its `*_raw.s` loops added, the output the same sample for
sample (`chroma/src/PROVENANCE.txt`). `common/opxy` is from open-xy under its MIT licence.
