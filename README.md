# ALEA

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="ALEA boot screen: one cycle of a stochastic wave, orange points joined by straight lines, each between two faint walls, a cloud of sand-coloured dots thrown round it; ALEA">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: the wave as it is now, six points between their walls, C4, CAUCHY; WILD, WALLS, POINTS, SWAY">
</p>
<p align="center">
  <img src="docs/screenshots/cloud.png" width="320" alt="ARP page, CLOUD ON: dots scattered round two held keys, drifting left as they age; DENSITY, SPREAD, GRAVITY, GRID">
  <img src="docs/screenshots/markov.png" width="320" alt="SEQ page, MARKOV 1 playing: three tracks of steps in blue, green and pink, orange marks where MARKOV played another note; FAITH, SIEVE, STEPS, RATE">
</p>

> [!WARNING]
> Tested on a real FM-1, but use at your own risk.

ALEA is a **stochastic synth** for the **M‑VAVE FM‑1**, after Iannis Xenakis. One cycle of the wave is a handful of
**points joined by straight lines**, and every cycle each point takes a **random step**. Still points: a pure tone.
Restless ones: it growls, chirps, screams. Its arpeggiator is a **CLOUD** of notes thrown round the keys you hold, and
its sequencer is **MARKOV**: three tracks that learn which note follows which in what you recorded, and improvise
with those odds.

- **The wave**: **WILD** (how far each point steps), **WALLS** (the two mirrors each point bounces between, round its
  home on a sine), **POINTS** (3 to 12 a cycle: buzzy to complex), **SWAY** (the points step in time too; far up,
  the pitch itself wanders).
- **The DICE** (on EDIT): where the points go is thrown with one of six distributions, as Xenakis threw them, and each
  is its own instrument: UNIFORM hisses, GAUSS breathes, CAUCHY cracks, LOGISTIC stutters, ARCSINE buzzes,
  EXPONENTIAL shimmers.
- **CHANCE** (the ALGORITHM encoder): the chance each note of the CLOUD and of MARKOV plays, 100 % at power-on. Turn it
  down to thin them out, back up to bring everything back.
- **SEL**: tap for **HOLD** (the notes go on), hold for **STORM** (everything wild while you hold it, and back).
- **CLOUD** (ARP): **DENSITY** (half a note to 20 notes a second), **SPREAD**, **GRAVITY** (pulled down, centred, lifted),
  **GRID** (0: notes fall at truly random moments, like rain; 100: on the sixteenths).
- **MARKOV** (SEQ): three tracks, each its own length and rate. **FAITH** 100: your phrase, exactly. Lower: it wanders,
  in your own habits, and comes back when you turn it up. Record note by note, or **overdub** while it loops. **SIEVE**: which steps may sound (every 3rd *or* every 5th...).
  Record the CLOUD straight into a track, and MARKOV learns from the cloud.
- **Three effects in parallel**: **GRAINS** (a granular cloud), **DRIFT** (an echo whose time takes a random walk),
  **PAVILION** (a large dark hall), and **CHAOS**: one knob for how restless all three are.
- One to six voices (MONO with GLIDE), TONE, an ADSR, an LFO (WILD, WALLS, PITCH, TONE; a **WALK** shape); 55 scales at the
  end, among them seven of Xenakis's **sieves**; 8 sounds and 8 USER slots. Every button does what it says; one page
  each.
- **Dinghy inside**: MIDI clock sync, MIDI in and out, USB audio, FM‑1 Mirror, the backup page.

[Read the operator manual](docs/OPERATOR-MANUAL.md) · [Credits and licenses](LICENSING.md) · [Changelog](CHANGELOG.md)

**Version 0.0.4** builds as `alea_0.0.4.fwsc` (on the `build` branch; a tagged release: `alea-0.0.4.fwsc`). The
host tests and the sound check pass.

## Build

ALEA builds like [Dinghy](https://github.com/zvenson/dinghy), the platform it is written on: Python 3 with Pillow,
the JieLi toolchain (`tools/get_toolchain.sh`) and three files of the JieLi AC79 SDK, then `sh build.sh` (macOS:
through Docker). `sh tests/run_host.sh` runs ALEA on your computer: the screens as PNG, the sound as WAV;
`python3 tests/sound_check.py` checks the pitch, the DICE, VOICES, CHANCE, WILD, SWAY and STORM, the CLOUD and its GRID, MARKOV's FAITH and
SIEVE, each effect, every sound and the worst case.
Every push to `main` builds the package on GitHub and leaves it on the `build` branch. A release is a pull request that
raises the version and adds to the changelog: merging it tags it and publishes the release.

## Credits

ALEA is written on [Dinghy](https://github.com/zvenson/dinghy) by zvenson (its platform, MIDI clock sync, MIDI,
mirror and backup kit), which carries the [Felucca](https://github.com/hugelton/Felucca) and
[SLOOP](https://github.com/isod89/sloop-fm1) platform work, as [CEPHEID](https://github.com/jaak-stjaaques/Cepheid) has
it. The scales, the voices' handling, the limiter and the look of the pages come from CEPHEID and through it from
[ROSIN](https://github.com/jaak-stjaaques/Rosin), [SKIRL](https://github.com/jaak-stjaaques/Skirl), [LARSEN](https://github.com/jaak-stjaaques/Larsen),
[SINEFX](https://github.com/jaak-stjaaques/SineFx), [SWELL](https://github.com/jaak-stjaaques/Swell),
[LOOPHEADS](https://github.com/jaak-stjaaques/LOOPHEADS-public) and [BUOY](https://github.com/jaak-stjaaques/BUOY). The
screen font is [IBM Plex Mono](https://github.com/IBM/plex). Dynamic stochastic synthesis (GENDY), the sieves, the
Markov chains and the clouds of notes are Iannis Xenakis's ideas (*Formalized Music*); ALEA's code for them is its own.
The name is the Latin for a die: *alea iacta est*.

The firmware is distributed under [GPL-3.0-only](LICENSE). The [full credits](LICENSING.md) keep the upstream notices
and list the separately licensed assets.
