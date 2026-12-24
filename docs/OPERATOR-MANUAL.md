# ALEA operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: one cycle of a stochastic wave, orange points joined by straight lines, each between two faint walls, a cloud of sand-coloured dots thrown round it; ALEA"></p>

ALEA is a **stochastic synth** for the **M‑VAVE FM‑1**, after the composer Iannis Xenakis. Most synths start from a
fixed wave and filter it. ALEA throws dice instead.

**One cycle of the wave is a handful of points joined by straight lines.** Every time the wave goes round, each point
takes a **random step**: up or down, earlier or later. Each point lives near a home on a sine wave, between **two
walls** it may not pass.

- **WILD** at 0: the points stand still and you hear a pure tone.
- A little: the tone shimmers and breathes, never quite the same twice.
- A lot: it growls, chirps, crackles and screams.

Where the points go is thrown with one of six **DICE** (on EDIT), the probability distributions Xenakis used, and
each sounds like a different instrument: a hiss, a breath, a pure tone that cracks, a stutter, a buzz, a shimmer.

The same idea runs through the rest of ALEA:

- The **ARP** is a **CLOUD**: hold some keys and it throws notes round them at random moments, like rain. Or on the
  beat, if you ask it to.
- The **SEQ** is **MARKOV**: record a phrase and it learns which note tends to follow which. With **FAITH** at 100 it
  plays your phrase back exactly. Turn FAITH down and it improvises new phrases with your habits: it sounds like you,
  but never repeats. Turn it back up and your phrase is back.
- The **effects** are **GRAINS** (your sound chopped into a cloud of grains), **DRIFT** (an echo whose time wanders)
  and **PAVILION** (a large dark hall), with one knob, **CHAOS**, for how restless all three are.

*Alea* is Latin for a die: *alea iacta est*, the die is cast.

```
 keys / MIDI ──► CLOUD (ARP) ──┐
 MARKOV (SEQ, 3 tracks) ───────┼─► SCALE ─► 6 VOICES: each a wave of POINTS, every point stepping at random
                               │            (WILD, WALLS, SWAY, thrown with the DICE) ─► TONE ─► ENV
                               │                                  │
                               │                 ┌────────────────┼──────────────────┐
                               │                 ▼                ▼                  ▼
                               │              GRAINS            DRIFT            PAVILION     (in parallel; CHAOS)
                               │                 └────────────────┴─► + the dry sound ─► LIMITER ─► out
```

**SEL** is yours to perform with: **tap it: HOLD** (the notes go on after you let go). **Hold it: STORM** (everything
goes wild while you hold it, and settles again when you let go).

## The first minute

1. Play **C4**: a soft, slowly shimmering tone (FIRST WALK). On HOME you see the wave itself: its points, and the
   walls they bounce between, moving.
2. Turn knob 1 (**WILD**) down to **STILL**: the points stop, the tone goes pure. Now turn it up slowly: the tone
   starts to breathe, then grain, then growl.
3. Turn knob 2 (**WALLS**) up: the points may wander further, and the sound gets bigger and rougher.
4. On **EDIT**, turn knob 1 (the **DICE**) and listen: UNIFORM hisses, GAUSS breathes, CAUCHY cracks, LOGISTIC
   stutters, ARCSINE buzzes, EXPONENTIAL shimmers.
5. **Hold SEL** for a moment: a STORM. Let go: it calms down.
6. Press **ARP** twice (to its page, then on): hold two keys. The CLOUD rains notes round them.
7. Press **REC**, play a little phrase on the keys one note at a time (SEL: a rest), press REC again, then **PLAY**.
   On the SEQ page turn knob 1 (**FAITH**) down: MARKOV starts improvising with your phrase. Turn **ALGORITHM**
   (CHANCE) down: fewer notes play, from the CLOUD and from MARKOV alike.

## The buttons

| Button | What it does |
| --- | --- |
| **HOME** | WILD, WALLS, POINTS, SWAY: the wave's walk. The picture: the wave as it is now, the note, the dice. |
| **EDIT** | DICE, TONE, VOICES (1 to 6), GLIDE. The picture: the DICE's distribution. |
| **ENV** | ATTACK, DECAY, SUSTAIN, RELEASE: every voice's envelope. |
| **FX** | GRAINS, DRIFT, PAVILION, CHAOS: the three effects and how restless they are, all on one page. |
| **LFO** | TARGET, RATE, DEPTH, SHAPE. LFO again: on / off. |
| **ARP** | The CLOUD: DENSITY, SPREAD, GRAVITY, GRID. ARP again: on / off. **Hold ARP: LATCH**. |
| **SEQ** | MARKOV, three tracks: FAITH, SIEVE, STEPS, RATE of the track SELECT picks. **Hold SEQ: clear that track**. |
| **GLO** | KEY, SCALE, TEMPO, PURE. GLO again: CONCERT, MIDI CH, SYNC. On GLO, the keys choose the KEY. |
| **SEL** | **Tap: HOLD**. The notes you play go on sounding after you let go of the keys. Tap again: they end. The SEL light glows while HOLD is on. **Hold it: STORM**: WILD, WALLS and SWAY swell up while you hold, and come back when you let go. While recording note by note: a rest. While overdubbing (REC with PLAY running), **hold it: erase** the steps the playhead passes. |
| **OCT− / OCT+** | The keyboard's octave (−2 .. +2). |
| **PLAY** | Starts and stops MARKOV's three tracks. |
| **REC** | Records into the chosen track (see SEQ). **Hold REC: clear all three tracks**. |
| **SAVE** | Saves the sound into a USER slot, and the GLO settings. |

| Encoder | |
| --- | --- |
| **SELECT** | The MARKOV track: 1, 2, 3 (it opens the SEQ page) |
| **ALGORITHM** | **CHANCE**, from any page: the chance each note of the CLOUD and of MARKOV plays (0 to 100 %, 100 % at power-on, not saved). Lower: they thin out, at random; 0: silence. Your recording and settings stay as they are. The CLOUD and SEQ pages show it while it is under 100 %. |
| **PRESETS** | The sounds: 8 factory, 8 USER |

The **sound line** under the title, on every page: the sound's name, **HOLD** or **STORM** while they are on (in the
name's place when both do not fit), a dot for each voice in use (lit while it sounds) and the output level.

## HOME: the wave

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME page: the wave as it is now, six points joined by straight lines, each between two faint walls; C4 and CAUCHY beside it; WILD 70%, WALLS 80%, POINTS 6, SWAY 46%"></p>

The picture is the newest note's wave as it is right now: its points, the straight lines between them, and the two
walls each point bounces between. It moves as the points walk. Beside it: the note and the DICE.

| Knob | | |
| --- | --- | --- |
| 1 | **WILD** | How often the points get new destinations, and how fast they move to them. **STILL** (0): the points stand on their sine, a pure tone. The first half of the knob is the gentle part; the top is noise. |
| 2 | **WALLS** | How far from its home on the sine a point may go. Narrow: the tone stays near a sine whatever WILD does. The wider the walls, the more the sine itself fades and the dice take over; at 100 it is nearly all dice. |
| 3 | **POINTS** | How many points make one cycle: 3 to 12. Few: simple and buzzy. Many: more detail, more complex timbres. |
| 4 | **SWAY** | The points also step in time: some segments get longer, others shorter. **EVEN** (0): evenly spaced. A little: the timbre moves. Past about 40 %: the pitch itself starts to wander, up to four semitones away at 100. |

The walk is set so it goes at the same pace on every note: a high note is not wilder than a low one.

## EDIT: the dice

<p align="center"><img src="screenshots/edit.png" width="320" alt="EDIT page: a histogram of the CAUCHY distribution, a tall spike in the middle and two at the edges; a small low-pass curve labelled TONE; DICE CAUCHY, TONE 2.3 KHZ, VOICES 6, GLIDE 14 MS"></p>

The picture shows the DICE: how often each size of step comes up (small steps in the middle, big ones at the edges),
and the TONE's cutoff.

| Knob | | |
| --- | --- | --- |
| 1 | **DICE** | Where the points go, and how they get there. Each point has a destination, thrown with the dice and as far as its WALLS allow; WILD says how often a new one is thrown and how fast the points move. Each dice is its own instrument: **UNIFORM**: anywhere, jumping at once: a restless **hiss**. **GAUSS**: mostly near the sine, gliding: a soft **breath**. **CAUCHY**: almost always on the sine, then a point flies out and falls back: a pure tone with **cracks**. **LOGISTIC**: holds, then jumps, then holds, with flat steps between the points: a bright, stepped **stutter**. **ARCSINE**: nearly always at the walls, flat steps, jumping: a hard, bright **buzz**. **EXPONENTIAL**: barely off the sine, gliding slowly: a gentle **shimmer**. Each voice keeps its loudness, so the dice change the sound, not the volume. |
| 2 | **TONE** | A low-pass on all the voices, 147 Hz to 12.5 kHz, **OPEN** at 100. Tames the fizz of a wild wave. |
| 3 | **VOICES** | How many voices play at once: **MONO** (one, the newest key on top, with GLIDE), **2** to **6** (each with its own walk; past that many notes, the oldest gives way). The sound line shows a dot for each voice in use. |
| 4 | **GLIDE** | MONO only: how long a note takes to slide to the next. |

## ENV

<p align="center"><img src="screenshots/env.png" width="320" alt="ENV page: the envelope's shape, a fast rise, a short decay to a high sustain, a release; ATTACK 7 MS, DECAY 84 MS, SUSTAIN 80%, RELEASE 60 MS"></p>

ATTACK, DECAY, SUSTAIN, RELEASE: every voice's envelope, for every note, from the keys, the CLOUD and MARKOV alike.

## FX: GRAINS, DRIFT, PAVILION and CHAOS

<p align="center"><img src="screenshots/fx.png" width="320" alt="FX page: three panels. GRAINS, a few dots in a dark box; DRIFT, a note and its echoes getting smaller; PAVILION, straight lines between two edges, like the shells of a building; GRAINS 60%, DRIFT 30%, PAVILION 30%, CHAOS 60%"></p>

Three effects, **in parallel**: each hears the voices, none hears the others. The picture: the grains as dots (to the
left: further back in time; up: higher), the echoes bending as DRIFT's time wanders, and the Philips Pavilion's ruled
shells, lit as the hall rings.

| Knob | | |
| --- | --- | --- |
| 1 | **GRAINS** | A granular cloud: the last moments of what you play, chopped into short grains (30 to 180 ms), each read from a little in the past, at its own pitch, somewhere between left and right. Turned up: more grains, and louder. Xenakis came up with the idea of sound made of grains. |
| 2 | **DRIFT** | An echo, a dotted eighth at the TEMPO, whose time takes a slow random walk: the repeats bend in pitch and smear, a bit like worn tape. Turned up: louder, more repeats. |
| 3 | **PAVILION** | A large, dark, plain hall: the one familiar effect, to glue it all together. Named after the Philips Pavilion that Xenakis designed for Expo 58. |
| 4 | **CHAOS** | How restless all three are. **TAME** (0): steady grains close to now at the note's own pitch, a regular echo, a calm hall. Turned up: the grains reach further back and scatter in pitch (by 100: up to a fifth, now and then an octave), the echo's time wanders further and faster, the hall's walls shift. |

## LFO

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO page: a wandering line (the WALK shape) and a dot on it; TARGET WILD, RATE 1.5 HZ, DEPTH 30%, SHAPE WALK"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **TARGET** | **WILD**, **WALLS**, **PITCH** (two semitones either way) or **TONE** (three octaves either way). |
| 2 | **RATE** | 0.02 to 10 Hz. |
| 3 | **DEPTH** | How much. Turning it up switches the LFO on. |
| 4 | **SHAPE** | SINE, TRIANGLE, SQUARE, RANDOM (a new value each half cycle), **WALK**: a random walk, wandering smoothly and bouncing off the ends; RATE sets how fast it wanders. |

LFO again: on / off.

## ARP: the CLOUD

<p align="center"><img src="screenshots/cloud.png" width="320" alt="ARP page, CLOUD ON: two dotted lines for two held keys, dots scattered round them, the newest on the right and bright, older ones drifting left and fading; DENSITY 10 A SEC, SPREAD 50%, GRAVITY CENTRE, GRID FREE"></p>

Press ARP (to its page), then ARP again: the CLOUD is on. Now **hold some keys**: instead of stepping through them in
order, the CLOUD throws notes round them, at random moments, always in the scale. **Hold ARP: LATCH** (let go of the
keys and it goes on; play new keys to start a new cloud).

The picture: the held keys as dotted lines across, and the last notes thrown as dots, the newest on the right,
drifting left and fading as they age.

| Knob | | |
| --- | --- | --- |
| 1 | **DENSITY** | How many notes: from one every two seconds to about 20 a second. On average: the moments are random (a Poisson stream, like raindrops). |
| 2 | **SPREAD** | How far the notes stray from the keys you hold: at 0, only the keys themselves; at 100, most within an octave, a few two. |
| 3 | **GRAVITY** | Pulls the cloud **DOWN** toward the low notes, keeps it at the **CENTRE**, or lifts it **UP**. |
| 4 | **GRID** | **FREE** (0): every note at a truly random moment, like rain. Turned up: more and more notes snap to the sixteenths of the TEMPO. **ON THE 16THS** (100): every note on the beat grid, still at random as to which sixteenths. One knob from texture to rhythm. |

Each note gets a slightly different loudness. With the CLOUD on, the keys feed the cloud: they do not play themselves.

## SEQ: MARKOV

<p align="center"><img src="screenshots/markov.png" width="320" alt="SEQ page, MARKOV 1 playing: three rows of steps, blue, green and pink, the first in a box; bars as high as their notes; small orange marks where MARKOV played another note than recorded; FAITH 80%, SIEVE ALL, STEPS 9, RATE 1/8"></p>

Three tracks, each with its own **length** and **rate**, so they drift against each other. **SELECT** picks the track
(the box); the knobs are that track's.

**Recording.** Choose the track with SELECT, press **REC**:

- **PLAY stopped**: the track starts afresh. Play notes one at a time; **SEL** puts in a rest. REC again: done. The
  track is as long as what you played.
- **PLAY running**: **overdub**. The track goes on looping, and you hear it all the while. Each note you play is added
  at the step where you play it (the nearest step, so a note a little early is not put a step too soon), and only that
  step changes; everything else stays. Take your time: go round as often as you like, REC again when you are done.
  **Hold SEL** while recording to erase: the steps the playhead passes are cleared for as long as you hold it.
- With the **CLOUD on**, what the cloud throws is recorded instead of the keys. So a random cloud becomes a phrase,
  and MARKOV learns its habits.

The tracks are in **steps of the scale**, so a new KEY or SCALE on GLO moves them straight away. **Hold SEQ**: clear the
chosen track. **Hold REC**: clear all three. Nothing is saved: every power-on starts empty.

**Playing.** At each step, MARKOV either plays what you recorded there, or (FAITH says how often) asks the recording
*"what usually comes after the note I just played?"* and picks one of those at random, with the odds of your phrase.
A note you played after C twice and after E once is twice as likely after C. It only ever plays notes (and rests) that
are in the recording. The picture marks the steps where it played something else in orange.

| Knob | | |
| --- | --- | --- |
| 1 | **FAITH** | **EXACT** (100): your phrase, every time round. Lower: more and more steps improvised in your habits. 0: all improvised. The track keeps its place, so turning FAITH back up brings your phrase back in time. |
| 2 | **SIEVE** | Which steps may sound, from another of Xenakis's ideas: **ALL**; **2** (every second step); **3**; and unions of them: **2&#124;3** sounds on every 2nd *or* every 3rd step, **3&#124;4+1** on every 3rd step *or* every 4th counting from the second... up to three at once. Plain to lopsided and odd. The dim steps in the picture are the ones the sieve keeps quiet. |
| 3 | **STEPS** | The track's length, 1 to 32. Longer than what you recorded: with FAITH under 100, MARKOV fills the extra steps with improvisation; at EXACT they are rests. |
| 4 | **RATE** | 1 BAR to 1/32 (with triplets). The tracks start at 1/8, 1/16 and 1/4. |

Each track plays one note at a time.

## GLO: the key, the scale, TEMPO and PURE

<p align="center"><img src="screenshots/glo.png" width="320" alt="GLO page: C, MINOR PENT, a keyboard with the scale's notes lit and the root orange; KEY C, SCALE MINOR PENT, TEMPO 100 BPM, PURE OFF"></p>

| Knob | | |
| --- | --- | --- |
| 1 | **KEY** | The root. Or press a key on the keyboard while GLO is open. |
| 2 | **SCALE** | 55 scales, common and exotic, the same as in ROSIN, SKIRL and CEPHEID, and at the end of the list seven of **Xenakis's sieves** (**SIEVE 3&#124;4**, **SIEVE 3&#124;4+1**, **SIEVE 3+1&#124;4**, **SIEVE 3&#124;4+2**, **SIEVE 4&#124;6+1**, **SIEVE 2+1&#124;3**, **SIEVE 6&#124;4+1&#124;3+2**): the notes that fall in any of a few residue classes. **3&#124;4+1** is every third semitone from the root, *or* every fourth from the one above it. Strange, but consistent. |
| 3 | **TEMPO** | 40 to 240 BPM (when no MIDI clock comes in). The CLOUD's grid, MARKOV and the DRIFT echo follow it. |
| 4 | **PURE** | Each note of the key as a pure interval against the root (just intonation). |

The scale comes **last**: the keys, the CLOUD and MARKOV all play steps of it, so every note is in the scale and a new
scale changes everything at once. There is no SCALE OFF.

<p align="center"><img src="screenshots/glo2.png" width="320" alt="GLO page 2: CONCERT A = 440, MIDI CH OMNI, SYNC AUTO"></p>

**GLO again**: **CONCERT** (the whole instrument up or down by up to 50 cents), **MIDI CH** (OMNI or 1 to 16), **SYNC**
(AUTO: a MIDI clock takes over when one comes in; INTERNAL: never).

## The sounds

| | |
| --- | --- |
| **FIRST WALK** | A soft tone that shimmers: eight points, GAUSS steps, a little hall. Where to start. |
| **BROWNIAN DRONE** | Slow and wide: twelve points with wide walls, a slow attack and a long release; the LFO walks the walls. Hold chords with HOLD. |
| **CAUCHY STORM** | Six points, CAUCHY dice: mostly calm with sudden cracks; grains and a restless CHAOS. |
| **GLASS SIEVE** | Four points, ARCSINE, barely wild: glassy, bell-like notes with a long tail and an echo. Try it with a sieve scale. |
| **POLYTOPE** | Twelve points, lots of grains and hall, the LFO moving the TONE: a big moving texture. |
| **PITHOPRAKTA** | Five points, UNIFORM, short notes, and a dense, wide CLOUD ready: turn the ARP on and hold some keys for pizzicato rain. |
| **SCREAM** | Everything up: LOGISTIC dice, wild, wide, swaying. Turn TONE down to tame it. |
| **MONO WANDER** | MONO with GLIDE, SWAY far up (the pitch wanders), the LFO walking the TONE: a voice that cannot sit still. |

## Safe for your ears

The output goes through a DC blocker and a smooth peak limiter, with a hard stop at about −6 dB behind it. Below the
limiter nothing bends the sound. The more voices sound at once, the quieter each one is, so a chord is about as loud
as a single note. The sound check (`tests/sound_check.py`) plays everything turned up at once (six voices, WILD, WALLS
and SWAY at 100, every effect and CHAOS at full, a dense CLOUD, the LFO, a STORM): the peak stays under the ceiling.
The HOME light comes on while the limiter is pulling hard.

## MIDI

Notes in (on MIDI CH) play the voices (or feed the CLOUD); the keys go out. **CC 1** (mod wheel): LFO depth. **CC 20**:
WILD. **CC 21**: WALLS. **CC 22**: POINTS. **CC 23**: SWAY. **CC 64** (sustain pedal): HOLD. **CC 80**: STORM (64 and
up: storming). CC 7: the volume. Program change: the sound. Clock in: the tempo and the transport (SYNC AUTO).
