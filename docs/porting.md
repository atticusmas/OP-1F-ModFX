# Porting Notes

These notes cover how Lint and Chroma's OP-XY code runs on the OP-1 Field, what is the same, what differs and why,
and what is not yet known. Nexus's port (mmockett/OP-1F-Nexus, `docs/porting.md`) covers the differences between
Open Field and Open-XY in general.

## What Runs Unchanged

`lint/src` and `chroma/src` are ModFX v1.9.3's folders, copied unchanged (each folder's `PROVENANCE.txt` lists the
files' git blob hashes). `common/opxy` is open-xy's headers at staging 9a6b1b8a, also unchanged. The packs compile
the effects with open-field's own compile step, which uses the same compiler and flags as open-xy's builds, and
`tools/compare_code.py` confirms that the machine code is the same: every function in Lint's namespace (13 functions,
5,514 instructions) and in Chroma's (12 functions, 9,618 instructions) matches an OP-XY build from `sdk.py compile`,
instruction for instruction, once addresses are named by what they point at.

## How the Pack Calls the Effect

| | OP-XY | OP-1 Field |
| --- | --- | --- |
| Rate and block | 44.1 kHz, 64 frames | 44.1 kHz, 64 frames |
| Where it sits | A send (FX I or II): the effect's return is added at the mixer | On a sound or the master, in place |
| Input | The send's mix of the tracks | The sound, or silence while switched off |
| Output | The return | The sound plus the return at the send level |
| Controls | Eight page words and four shift words | Four values, plus a row the pack keeps in the sound |
| Transport | The OP-XY's clock | The OP-1 Field's tempo period and play state |
| Stack | The OP-XY's audio thread | 1 KiB allowed, so the pack switches to 8 KiB of its own |

`common/effect_pack.h` does the OP-1 Field side. Each block it builds the twelve words as the OP-XY's adapter does
(`round(knob x 0x7fffffff / 32767)` for the page, the bucket's middle for each choice), copies the dry sound, runs the
effect on its own stack, and adds the return at `round(level x 0x7fffffff / 100)`.

**Controls:** the OP-1 Field gives an effect four values, which its LFOs and MIDI move. They are page 1. Page 2, the
shift row and the send level are kept by the pack as a level 7 value (`lint_row` or `chroma_row`) in each synth sound,
drum sound and the master, written as nine numbers.

**Transport:** Chroma reads the tempo and the tape's position. The pack gives it the tempo in tenths of a BPM from the
OP-1 Field's period, and counts 96ths while the tape plays. The test checks the tempo is within a tenth of a BPM and
the count within one 96th from 20 to 300 BPM. The count starts when the effect starts rather than at the tape's
start, which only moves where Chroma's tempo-synced cycles begin.

**The stack:** Open Field allows an effect's `process` 1 KiB of the audio thread's stack, and Lint's `process` needs
about 1.1 KiB with what it calls. `common/stack.s` switches to an 8 KiB stack in the effect's working memory for the
call and back after it.

**Quiet tails:** once the effect is switched off and its return has stayed below 2^16 (-90 dB) for 690 blocks (one
second), the pack stops calling the effect until it is switched on or starts anew. Open Field asks this of every
effect. In the test the OP-XY's return in those blocks was exactly 0.

## What the Tests Show

`tests/run.sh` runs both tests in Docker (32-bit Linux, as open-field's own host tests do).

- **Parity:** 47,300 blocks of Lint and 55,700 of Chroma, across every preset at two send levels and tempos, every
  shift choice, every control swept and jumped on the master and a drum sound, and switching off and on with tails
  ringing out. The pack's return and output equal the OP-XY's for every sample.
- **Screens:** each page drawn by the pack's own frame function, saved for page 1, page 2, the shift row, the send
  level and preset row, switched off, and every preset. The test also draws 240 frames onto the display's two held
  pictures, as the OP-1 Field does, and checks that each matches what the screen code drew, which it does with no
  pixel different.

## The Screen

The effect's own `display.cpp` fills the OP-XY's frame of nodes and paths each frame, as on the OP-XY.
`common/drawhost.h` draws it in colour at 480 by 224: still artwork once into a cache, then only the nodes that moved,
into rectangles that are copied onto the held picture. Each effect's `pack.cpp` maps its greys to colours by node, and
says which controls move which nodes for the knobs' tints. The OP-XY header's bars become the legend band. The
effect's text slots are drawn in the base's font.

The page draws its screen 30 times a second. At rest Lint changes about 150 pixels a frame and Chroma about 2,900, as
Chroma's light moves all the time.

## Measured on the OP-1 Field

The first test builds (timing builds of 30 November 2026) ran on an OP-1 Field with OS 1.7.3+1 and Open Field 0.31
for about two minutes of playing, with Nexus as the engine.

- **The stack switch:** both effects ran on the pack's own stack throughout, with no fault and nothing switched off.
- **Cycles:** Lint took 43,000-58,000 cycles a block on average, depending on its settings, and 69,000 at most.
  Chroma took 49,000-74,000 on average and about 88,000 at most, with one block of 121,000. The recipes now declare
  72,000 for Lint and 84,000 for Chroma, which is Open Field's limit. The base switches an effect off only if eight
  calls in a second pass twice the declared figure, which neither came near.
- **The page:** the display drew a frame every 17-20 ms on average with either page up, and the effect's screen moves
  on every other frame. Our share of a frame averaged 1.5-8.5 ms, with single frames of up to 50-60 ms when a preset
  or a row changes much of the picture.
