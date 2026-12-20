# Changelog

## 0.0.2

- **The DICE sound different now.** Each distribution keeps its own shape (they were all scaled alike), and most of
  each step is the throw itself (it was mostly a drift that summed many throws, which sounds the same whatever the
  dice). At the same WILD: ARCSINE is the roughest, UNIFORM next, then GAUSS, LOGISTIC, CAUCHY (calm, with sudden leaps
  twice as far as any other) and EXPONENTIAL (the gentlest).
- **ALGORITHM is CHANCE**: the chance each note of the CLOUD and of MARKOV plays, 100 % at power-on (it changed the
  DICE, which stay on EDIT). Shown on the CLOUD and SEQ pages while under 100 %.
- **VOICES: MONO, 2, 3, 4, 5 or 6**; the sound line shows a dot for each voice in use.
- The sound line: HOLD and STORM no longer write over the voices' dots (when the name and the tag do not both fit,
  the tag takes the name's place).
- The sound check: the DICE, VOICES and CHANCE.

## 0.0.1

The first ALEA, on Dinghy (taken from CEPHEID 0.0.3's platform): a stochastic synth after Iannis Xenakis. See
[the operator manual](docs/OPERATOR-MANUAL.md).

- **The wave**: one cycle is 3 to 12 **POINTS** joined by straight lines; every cycle each point takes a random step.
  **WILD** (how far), **WALLS** (the mirrors round each point's home on a sine), **SWAY** (the points step in time too;
  far up, the pitch wanders). The walk goes at the same pace on every key.
- **The DICE** (ALGORITHM): UNIFORM, GAUSS, CAUCHY, LOGISTIC, ARCSINE, EXPONENTIAL.
- **SEL**: tap for HOLD, hold for STORM (everything wild while held).
- **CLOUD** (the ARP): DENSITY, SPREAD, GRAVITY, GRID (free as rain .. on the sixteenths); LATCH.
- **MARKOV** (the SEQ): three tracks, each its own length and rate; FAITH (exact .. improvised in the recording's
  habits), SIEVE (12 sieves of steps), STEPS, RATE; record the keys, or the CLOUD.
- **The effects, in parallel**: GRAINS, DRIFT (an echo whose time walks), PAVILION (a large dark hall), and CHAOS.
- Six voices or MONO with GLIDE, TONE, an ADSR, an LFO (WILD, WALLS, PITCH, TONE; a WALK shape), 55 scales with seven
  of Xenakis's sieves at the end, PURE, CONCERT, 8 factory sounds and 8 USER slots, MIDI (CC 20-23, the sustain pedal
  for HOLD, CC 80 for STORM).
- The sound check: the pitch of every key, WILD, the walk's pace across the keyboard, SWAY, STORM, the CLOUD and its
  GRID, MARKOV's FAITH (exact, and improvising only with learned notes) and SIEVE, each effect, every sound, the worst
  case under the limiter, LATCH, a new KEY moving a recorded track.
