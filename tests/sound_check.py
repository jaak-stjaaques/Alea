#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""ALEA's sound check: the firmware on the computer (the host build), driven through the FM-1's panel.

  python3 tests/sound_check.py

  PITCH     every key, WILD 0 (STILL: the points stand on their sine), SWAY 0, the effects off, the CHROMATIC scale: the
            pitch against the key, in cents
  DICE      every DICE on one note, WILD 60: each its own: ARCSINE far rougher than EXPONENTIAL, CAUCHY calm with
            leaps
  VOICES    VOICES 2, four keys held one after another: only the last two sound
  OVERDUB   PLAY running, REC on: the track goes on looping, a note played into its rest is added and the rest of the
            phrase stays; SEL held while recording erases the step it passes, nothing else
  CHANCE    ALGORITHM (CHANCE) at 0: the CLOUD silent; at 50: about half its notes
  WILD      WILD 0, 50, 100 on one note: the wave gets rougher (its slope's RMS against a sine's), never over the ceiling
  STEADY    WILD 100 on C2, C4 and C6: about as rough (each step is scaled by the cycle's length: high notes not wilder)
  SWAY      SWAY 0: the pitch holds; SWAY 100: it wanders
  STORM     SEL held: the wave goes wild while it is held, and calms down after
  CLOUD     ARP on, a key held: notes at random moments, about DENSITY a second, round the key; GRID 100: on the sixteenths
  MARKOV    a phrase recorded note by note, PLAY: FAITH 100 plays it back as recorded, every time round; FAITH 0 plays
            other orders, but only notes it learned; SIEVE 2: half the steps
  EFFECTS   each effect alone: GRAINS, DRIFT and PAVILION go on sounding after the note
  SOUNDS    every factory sound: a chord, then a phrase. LOUD (RMS of its loudest half second), PEAK, DC
  WORST     everything up: six voices, WILD, WALLS and SWAY 100, every effect and CHAOS full, a dense CLOUD, STORM
  LATCH     hold ARP: the cloud goes on once the keys are let go
  TRANSPOSE a key pressed on the GLO page moves the KEY, and the recorded track with it
A scenario FAILS when PEAK > 17500 (the soft ceiling sits at 16000), the DC > 300, a pitch is off by more than 4 cents,
a sound is silent, or something above does not happen. The WAVs: build/host/check/. With DINGHY_PERF=1 (Linux) the
worst case also prints the instructions a sample."""
import array
import math
import os
import subprocess
import sys
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build/host/check"
BIN = OUT / "dinghy"
FS = 44100

OCT_DN, OCT_UP, FX, SEL, ENV, LFO, EDIT, GLO, HOME, SAVE, ARP, SEQ, PLAY, REC = range(14)
E_SEL, E_ALG, K1, K2, K3, K4, E_PRE = range(7)
FACTORY = ["FIRST WALK", "BROWNIAN DRONE", "CAUCHY STORM", "GLASS SIEVE", "POLYTOPE", "PITHOPRAKTA", "SCREAM",
           "MONO WANDER"]
C2, C4, E4, G4, C5, C6 = 1 << 31, 1 << 7, 1 << 11, 1 << 14, 1 << 19, 1 << 26   # (C2 and C6: OCT- / OCT+ below)
fails = []


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    subprocess.run(["cc", "-O2", "-Wall", "-Wno-unused-function", "-DDINGHY_HOST", '-DAPP_VER="check"',
                    "-Ifirmware/hal", "-Ifirmware/src", "-Ifirmware/gen", "-o", str(BIN), "firmware/src/dinghy.c"],
                   cwd=ROOT, check=True)


def run(name, lines, end, perf=False):
    script = OUT / f"{name}.txt"
    script.write_text("\n".join(lines + [f"{end} end"]) + "\n")
    env = dict(os.environ)
    if perf:
        env["DINGHY_PERF"] = "1"
    r = subprocess.run([str(BIN), str(OUT / name), str(script)], cwd=ROOT, check=True, capture_output=True, text=True, env=env)
    if perf:
        for line in r.stdout.splitlines():
            if line.startswith("perf"):
                print("        " + line)
    with wave.open(str(OUT / f"{name}.wav")) as w:
        a = array.array("h", w.readframes(w.getnframes()))
    return a[0::2]


def rms(x):
    return math.sqrt(sum(v * v for v in x) / len(x)) if x else 0.0


def seg(a, t0, t1):
    return a[int(t0 * FS):int(t1 * FS)]


def loud(x):
    """The RMS of the loudest half second."""
    n, best = FS // 2, 0.0
    for i in range(0, max(1, len(x) - n), FS // 10):
        best = max(best, rms(x[i:i + n]))
    return best


def freq(x):
    """The frequency of a clean tone: upward zero crossings, interpolated."""
    c = []
    for i in range(1, len(x)):
        if x[i - 1] < 0 <= x[i]:
            c.append(i - 1 + (-x[i - 1]) / (x[i] - x[i - 1]))
    return (len(c) - 1) * FS / (c[-1] - c[0]) if len(c) > 2 else 0.0


def cents(f, midi):
    return 1200 * math.log2(f / (440 * 2 ** ((midi - 69) / 12))) if f > 0 else 9999.0


def rough(x, midi):
    """How rough the wave is: its slope's RMS against a sine's of the same level and pitch (1.0: as smooth as a sine)."""
    d = [x[i] - x[i - 1] for i in range(1, len(x))]
    f = 440 * 2 ** ((midi - 69) / 12)
    return rms(d) / (rms(x) * 2 * math.pi * f / FS + 1e-9)


def onsets(x, t0, t1, thr=900):
    """The moments notes start: a 2 ms frame that jumps over THR and to three times the one before (seconds)."""
    a, out, n = seg(x, t0, t1), [], int(0.002 * FS)
    prev, last = 0.0, -1.0
    for i in range(0, len(a) - n, n):
        e = max(abs(v) for v in a[i:i + n])
        t = t0 + i / FS
        if e > thr and e > 3 * prev and t - last > 0.025:
            out.append(t)
            last = t
        prev = max(e, 1.0)
    return out


def onset_freqs(x, t0, t1):
    """The pitch of each note between t0 and t1 that starts out of silence (from 20 to 110 ms into it)."""
    a, out, i, n = seg(x, t0, t1), [], 0, int(0.005 * FS)
    while i < len(a) - int(0.12 * FS):
        if max(abs(v) for v in a[i:i + n]) > 1000 and (i < n or max(abs(v) for v in a[i - n:i]) < 60):
            out.append(freq(a[i + int(0.02 * FS):i + int(0.11 * FS)]))
            i += int(0.12 * FS)
        else:
            i += n
    return out


def cyc(s, midi):
    """How much the wave changes from one cycle to the next (the RMS of the difference, against the wave's)."""
    per = int(round(FS / (440 * 2 ** ((midi - 69) / 12))))
    return rms([s[i] - s[i - per] for i in range(per, len(s))]) / (rms(s) + 1e-9)


def check(ok, what):
    print(("  ok    " if ok else "  FAIL  ") + what)
    if not ok:
        fails.append(what)


def measure(name, a, t0, t1):
    s = seg(a, t0, t1)
    lev, peak, dc, ld = rms(s), max(abs(v) for v in a), sum(s) / max(1, len(s)), loud(s)
    ok = peak <= 17500 and abs(dc) <= 300 and ld > 600
    check(ok, f"{name:15s} LOUD {ld:6.0f}  LEVEL {lev:6.0f}  PEAK {peak:6d}  DC {dc:+5.0f}")
    return ld


# DRY: the effects off (GRAINS, DRIFT, PAVILION 0), CHAOS 0
DRY = ["100 btn 2", f"110 enc {K1} -50", f"120 enc {K2} -50", f"130 enc {K3} -50", f"140 enc {K4} -50", "150 btn 8"]
# STILL: WILD 0, SWAY 0, 16 points; TONE open; the CHROMATIC scale
STILL = DRY + [f"200 enc {K1} -100", f"210 enc {K4} -100", f"220 enc {K3} 13", "230 btn 6", f"240 enc {K2} 50",
               "300 btn 7", f"320 enc {K2} -4", "400 btn 8"]
# PERC: a short envelope (no sustain), for counting notes
PERC = ["500 btn 4", f"510 enc {K1} -50", f"530 enc {K3} -50", f"540 enc {K4} -15", "560 btn 8"]


def pitch():
    print("PITCH")
    lines, t = list(STILL), 1000
    for k in range(27):
        lines += [f"{t} keys {1 << k}", f"{t + 400} keys 0"]
        t += 500
    a = run("pitch", lines, t + 200)
    worst = 0.0
    for k in range(27):
        t0 = 1.0 + k * 0.5
        f = freq(seg(a, t0 + 0.1, t0 + 0.35))
        worst = max(worst, abs(cents(f, 53 + k)))
    check(worst < 4, f"27 keys F3 .. G5 in tune: the worst {worst:.2f} cents off")


def wild():
    print("WILD")
    r = []
    for w in (0, 50, 100):
        lines = STILL + [f"600 enc {K1} {w}", f"1000 keys {C4}", "3000 keys 0"]
        a = run(f"wild{w}", lines, 3500)
        r.append(cyc(seg(a, 1.5, 2.9), 60))
        peak = max(abs(v) for v in a)
        check(peak <= 17500, f"WILD {w:3d}: the wave changes {r[-1]:.2f} from one cycle to the next, PEAK {peak}")
    check(r[0] < 0.03 and r[1] > 2 * r[0] and r[2] > 2 * r[1], f"wilder with WILD: {r[0]:.3f}, {r[1]:.2f}, {r[2]:.2f}")


def steady():
    print("STEADY")
    r = []
    for name, oct_btns, key, midi in (("C2", [OCT_DN, OCT_DN], 1 << 7, 36), ("C4", [], C4, 60), ("C6", [OCT_UP, OCT_UP], 1 << 7, 84)):
        lines = STILL + [f"600 enc {K1} 100"] + [f"{700 + 50 * i} btn {b}" for i, b in enumerate(oct_btns)]
        lines += [f"1000 keys {key}", "3000 keys 0"]
        a = run(f"steady{name}", lines, 3500)
        # (how far the wave strays from its still self: the RMS of the difference from one cycle to the next)
        s = seg(a, 1.5, 2.9)                    # (the change over the same time on every key: one cycle of C2)
        per = FS / (440 * 2 ** ((midi - 69) / 12))
        lag = int(round(round(FS / 65.41 / per) * per))
        r.append(rms([s[i] - s[i - lag] for i in range(lag, len(s))]) / (rms(s) + 1e-9))
    lo, hi = min(r), max(r)
    check(hi / lo < 2, f"WILD 100 about as wild on C2, C4, C6: change in 15 ms {r[0]:.2f}, {r[1]:.2f}, {r[2]:.2f}")


def dice():
    print("DICE")
    names = ["UNIFORM", "GAUSS", "CAUCHY", "LOGISTIC", "ARCSINE", "EXPONENTIAL"]
    bright, change, level, leap = [], [], [], []
    per = int(round(FS / 261.63))
    for d in range(6):
        lines = STILL + [f"600 enc {K1} 30", "650 btn 6", f"660 enc {K1} -9", f"670 enc {K1} {d}", "680 btn 8",
                         f"1000 keys {C4}", "4000 keys 0"]
        a = run(f"dice{d}", lines, 4500)
        s = seg(a, 1.5, 3.9)
        bright.append(rough(s, 60))             # (how steep the wave is against a sine: its brightness)
        change.append(cyc(s, 60))
        level.append(rms(s))
        ch = sorted(rms([s[i] - s[i - per] for i in range(k, k + per)]) for k in range(per, len(s) - per, per))
        leap.append(ch[int(len(ch) * 0.98)] / (ch[len(ch) // 2] + 1))
        peak = max(abs(v) for v in a)
        check(peak <= 17500, f"{names[d]:11s}: steep x{bright[-1]:4.1f} a sine, change a cycle {change[-1]:.2f}, "
                             f"its jumps x{leap[-1]:4.1f}, RMS {level[-1]:4.0f}, PEAK {peak}")
    smooth = max(bright[1], bright[2], bright[5])
    check(min(bright[3], bright[4]) > 2 * smooth, f"ARCSINE and LOGISTIC (flat steps) over twice as bright as the smooth ones")
    check(change[0] > 5 * change[1] and change[4] > 5 * change[1], f"UNIFORM and ARCSINE restless, GAUSS gentle: {change[0]:.2f}, {change[4]:.2f} / {change[1]:.2f}")
    check(change[5] <= min(change) + 0.005 and leap[2] > 2 * leap[5], f"EXPONENTIAL the stillest; CAUCHY cracks (jumps x{leap[2]:.1f} against x{leap[5]:.1f})")
    check(max(level) / min(level) < 1.5, f"all as loud: RMS {min(level):.0f} .. {max(level):.0f}")


def goertzel(x, f):
    c, s1, s2 = 2 * math.cos(2 * math.pi * f / FS), 0.0, 0.0
    for v in x:
        s1, s2 = v + c * s1 - s2, s1
    return math.sqrt(max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) / len(x)


def voices():
    print("VOICES")
    lines = STILL + ["600 btn 6", f"610 enc {K3} -4", "620 btn 8",   # (6 -> 2)
                     f"1000 keys {C4}", f"1100 keys {C4 | E4}", f"1200 keys {C4 | E4 | G4}", f"1300 keys {C4 | E4 | G4 | C5}",
                     "3000 keys 0"]
    a = run("voices2", lines, 3500)
    s = seg(a, 1.8, 2.8)
    e = [goertzel(s, 440 * 2 ** ((m - 69) / 12)) for m in (60, 64, 67, 72)]
    check(e[2] > 10 * e[0] and e[3] > 10 * e[1], f"VOICES 2: G4 and C5 sound ({e[2]:.0f}, {e[3]:.0f}), C4 and E4 gave way ({e[0]:.0f}, {e[1]:.0f})")


def overdub():
    print("OVERDUB")
    # C4 E4 G4 (rest) C5, note by note; FAITH 100; PLAY at 2.0 s: a step every 0.3 s, round every 1.5 s
    rec = ["800 btn 13", f"900 keys {C4}", "950 keys 0", f"1000 keys {E4}", "1050 keys 0", f"1100 keys {G4}", "1150 keys 0",
           "1200 btn 3", f"1300 keys {C5}", "1350 keys 0", "1400 btn 13", "1500 btn 11", f"1550 enc {K1} 20"]
    a4 = 1 << 16
    lines = STILL + PERC + rec + ["2000 btn 12",
                                  "3000 btn 13",                      # REC while it loops
                                  f"4420 keys {a4}", "4520 keys 0",   # A4 into the rest (step 4: 4.4 s)
                                  "5000 btn 13",                      # REC off
                                  "9300 btn 13", "9700 btndown 3", "10100 btnup 3", "10600 btn 13"]   # erase what passes ~10.0 s
    a = run("overdub", lines, 14000)
    def notes(t0, t1):                          # (every note's pitch, from 20 to 110 ms after it starts)
        out = []
        for t in onsets(a, t0, t1):
            f = freq(seg(a, t + 0.02, t + 0.11))
            if f > 0:
                out.append(round(69 + 12 * math.log2(f / 440)))
        return out
    during = notes(2.0, 4.35)
    after = notes(5.9, 9.4)
    erased = notes(10.4, 13.9)
    want = [60, 64, 67, 69, 72]
    check(during[:3] == [60, 64, 67], f"REC on, the track goes on playing: {' '.join(map(str, during))}")
    k = after.index(60) if 60 in after else -1
    check(k >= 0 and after[k:k + 5] == want and set(after) == set(want),
          f"the note added into the rest, the phrase kept: {' '.join(map(str, after))}")
    check(67 not in erased and set(erased) == {60, 64, 69, 72}, f"SEL held: the step it passed (G4) erased, the rest kept: {' '.join(map(str, erased))}")


def chance():
    print("CHANCE")
    base = STILL + PERC + ["700 btn 10", "750 btn 10"]
    full = run("chance100", base + [f"800 enc {K1} 15", f"1000 keys {C4}", "21000 keys 0"], 21500)
    half = run("chance50", base + [f"800 enc {K1} 15", f"820 enc {E_ALG} -10", f"1000 keys {C4}", "21000 keys 0"], 21500)
    none = run("chance0", base + [f"800 enc {K1} 15", f"820 enc {E_ALG} -20", f"1000 keys {C4}", "21000 keys 0"], 21500)
    n1, n2 = len(onsets(full, 1.0, 21.0)), len(onsets(half, 1.0, 21.0))
    q = rms(seg(none, 1.0, 21.0))
    check(0.3 < n2 / max(1, n1) < 0.75 and q < 5, f"CHANCE 50: {n2} notes where 100 played {n1}; CHANCE 0: silent (RMS {q:.1f})")


def sway():
    print("SWAY")
    sd = []
    for v in (0, 100):
        lines = STILL + [f"600 enc {K4} {v}", f"1000 keys {C4}", "5000 keys 0"]
        a = run(f"sway{v}", lines, 5500)
        fs = [freq(seg(a, t, t + 0.12)) for t in [1.5 + 0.2 * i for i in range(16)]]
        cs = [cents(f, 60) for f in fs if f > 0]
        m = sum(cs) / len(cs)
        sd.append(math.sqrt(sum((c - m) ** 2 for c in cs) / len(cs)))
    check(sd[0] < 3 and sd[1] > 15, f"SWAY 0 holds the pitch (+-{sd[0]:.1f} cents), SWAY 100 wanders (+-{sd[1]:.0f} cents)")


def storm():
    print("STORM")
    lines = STILL + [f"1000 keys {C4}", "2500 btndown 3", "4000 btnup 3", "7500 keys 0"]
    a = run("storm", lines, 8000)
    before, during, after = cyc(seg(a, 1.5, 2.4), 60), cyc(seg(a, 3.2, 3.9), 60), cyc(seg(a, 6.3, 7.3), 60)
    check(during > 0.3 and before < 0.02 and after < during / 4,
          f"SEL held: the wave's change a cycle {before:.3f} -> {during:.2f} in the STORM -> {after:.3f} after")


def cloud():
    print("CLOUD")
    base = STILL + PERC + ["700 btn 10", "750 btn 10"]
    a = run("cloud", base + [f"1000 keys {C4}", "9000 keys 0"], 9500)
    on = onsets(a, 1.0, 9.0)
    rate = len(on) / 8.0
    check(2.0 < rate < 6.5, f"DENSITY 40: {rate:.1f} notes a second (want about 3.6)")
    fs = [f for f in onset_freqs(a, 1.0, 9.0) if f > 0]
    spread = max(abs(1200 * math.log2(f / 261.63)) for f in fs) if fs else 0
    near = sorted(abs(cents(f, 60)) for f in fs)
    p90 = near[int(len(near) * 0.9)] if near else 9999
    kinds = len(set(round(cents(f, 60) / 100) for f in fs))
    check(kinds >= 3 and p90 < 700, f"round the key (SPREAD 30): {kinds} different notes, nine in ten within {p90:.0f} cents")
    # GRID 100 at 100 BPM: on the sixteenths (150 ms)
    b = run("cloud_grid", base + [f"810 enc {K4} 20", f"820 enc {K1} 15", f"1000 keys {C4}", "9000 keys 0"], 9500)
    on = onsets(b, 1.2, 9.0)
    gaps = [on[i] - on[i - 1] for i in range(1, len(on))]
    off = [abs(g / 0.15 - round(g / 0.15)) * 150 for g in gaps]
    worst = max(off) if off else 99
    check(len(on) > 10 and worst < 8, f"GRID 100: {len(on)} notes, every gap a whole number of sixteenths (worst {worst:.1f} ms off)")


def markov():
    print("MARKOV")
    # a phrase on track 1, note by note: C4 E4 G4 (rest) C5; 1/8 at 100 BPM: 0.3 s a step, 1.5 s round
    rec = ["800 btn 13", f"900 keys {C4}", "950 keys 0", f"1000 keys {E4}", "1050 keys 0", f"1100 keys {G4}", "1150 keys 0",
           "1200 btn 3", f"1300 keys {C5}", "1350 keys 0", "1400 btn 13"]
    learned = {60, 64, 67, 72}
    a = run("markov100", STILL + PERC + rec + ["1500 btn 11", f"1550 enc {K1} 20", "2000 btn 12"], 12000)
    notes = [round(69 + 12 * math.log2(f / 440)) for f in onset_freqs(a, 2.0, 11.9) if f > 0]
    want = [60, 64, 67, 72] * 10
    k = next((i for i in range(len(notes)) if notes[i:i + 4] == want[:4]), -1)
    ok = k >= 0 and notes[k:k + 16] == want[:len(notes[k:k + 16])] and len(notes[k:]) >= 12
    check(ok, f"FAITH 100: the phrase every time round ({' '.join(map(str, notes[:12]))} ...)")
    b = run("markov0", STILL + PERC + rec + ["1500 btn 11", f"1550 enc {K1} -50", "2000 btn 12"], 16000)
    notes0 = [round(69 + 12 * math.log2(f / 440)) for f in onset_freqs(b, 2.0, 15.9) if f > 0]
    others = sum(1 for i in range(len(notes0) - 3) if notes0[i:i + 4] != [60, 64, 67, 72] and notes0[i:i + 4] not in
                 ([64, 67, 72, 60], [67, 72, 60, 64], [72, 60, 64, 67]))
    check(len(notes0) > 12 and set(notes0) <= learned and others > 3,
          f"FAITH 0: other orders ({' '.join(map(str, notes0[:12]))} ...), only the notes it learned")
    c = run("markov_sieve", STILL + PERC + rec + ["1500 btn 11", f"1550 enc {K1} 20", f"1600 enc {K2} 1", "2000 btn 12"], 12000)
    n100, n2 = len(onsets(a, 2.0, 11.9)), len(onsets(c, 2.0, 11.9))
    check(0.3 < n2 / max(1, n100) < 0.75, f"SIEVE 2: {n2} notes where ALL played {n100}")


def effects():
    print("EFFECTS")
    tails = {}
    for name, knob in (("NONE", None), ("GRAINS", K1), ("DRIFT", K2), ("PAVILION", K3)):
        lines = STILL + ["600 enc {} 30".format(K1), "650 btn 4", f"660 enc {K4} -50", "670 btn 2"]
        if knob is not None:
            lines += [f"700 enc {knob} 40"]
        lines += [f"1000 keys {C4}", "1500 keys 0"]
        a = run(f"fx_{name.lower()}", lines, 3500)
        tails[name] = rms(seg(a, 1.6, 2.0))
        peak = max(abs(v) for v in a)
        if knob is not None:
            check(tails[name] > 8 * tails["NONE"] + 30 and peak <= 17500,
                  f"{name:8s}: sounds on after the note (RMS {tails[name]:.0f}, dry {tails['NONE']:.0f}), PEAK {peak}")


def sounds():
    print("SOUNDS")
    phrase = [C4, E4, G4, C5, G4, 1 << 9, C4]
    levels = []
    for i, name in enumerate(FACTORY):
        lines = [f"100 enc {E_PRE} {i}"] if i else []
        lines += [f"1000 keys {C4 | E4 | G4}", "3500 keys 0"]
        t = 4000
        for k in phrase:
            lines += [f"{t} keys {k}"]
            t += 450
        lines += [f"{t} keys 0"]
        a = run(f"sound{i}", lines, t + 3000)
        levels.append(measure(name, a, 1.0, t / 1000))
    lo, hi = min(levels), max(levels)
    check(hi / lo < 4, f"the sounds as loud as each other within 12 dB ({20 * math.log10(hi / lo):.1f} dB apart)")


def worst():
    print("WORST")
    lines = [f"100 enc {K1} 100", f"120 enc {K2} 100", f"140 enc {K3} 20", f"160 enc {K4} 100",
             "200 btn 2", f"220 enc {K1} 50", f"240 enc {K2} 50", f"260 enc {K3} 50", f"280 enc {K4} 50",
             "300 btn 6", f"320 enc {K2} 50",
             "400 btn 5", "420 btn 5", f"440 enc {K3} 50",
             "500 btn 10", "550 btn 10", f"560 enc {K1} 50", f"570 enc {K2} 50",
             "600 btn 8", "1000 btndown 3", "1500 keys 0x84881"]
    a = run("worst", lines + ["9000 keys 0", "9100 btnup 3"], 13000, perf=True)
    measure("EVERYTHING", a, 2.0, 9.0)
    b = run("worst_poly", [f"100 enc {K1} 100", f"120 enc {K2} 100", f"140 enc {K3} 20", f"160 enc {K4} 100",
                           "200 btn 2", f"220 enc {K1} 50", f"240 enc {K2} 50", f"260 enc {K3} 50", f"280 enc {K4} 50",
                           "300 btn 8", "1500 keys 0x94A891"], 9000, perf=True)
    measure("SIX VOICES", b, 2.0, 8.0)


def latch():
    print("LATCH")
    base = DRY + ["1000 btn 10", "1050 btn 10"]
    on = run("latch", base + ["1100 btndown 10", "1900 btnup 10", f"2000 keys {1 << 12}", "2300 keys 0"], 6000)
    off = run("nolatch", base + [f"2000 keys {1 << 12}", "2300 keys 0"], 6000)
    a, b = rms(seg(on, 3.5, 5.8)), rms(seg(off, 3.5, 5.8))
    check(a > 300 and b < a / 20, f"hold ARP: the cloud goes on after the keys are let go (RMS {a:.0f}; unlatched: {b:.0f})")


def transpose():
    print("TRANSPOSE")
    lines = STILL + PERC + ["800 btn 13", f"900 keys {C4}", "950 keys 0", "1000 btn 13", "1100 btn 11", f"1150 enc {K1} 20",
                            f"1160 enc {K3} -3", "1400 btn 12", "4000 btn 7", f"4100 keys {1 << 21}", "4200 keys 0"]
    a = run("transpose", lines, 7500)
    f0, f1 = [f for f in onset_freqs(a, 1.5, 3.9) if f > 0], [f for f in onset_freqs(a, 4.6, 7.4) if f > 0]
    if not f0 or not f1:
        check(False, f"the track plays, before and after the key on GLO ({len(f0)} and {len(f1)} notes heard)")
        return
    c = 1200 * math.log2(sum(f1) / len(f1) / (sum(f0) / len(f0)))
    check(abs(c - 200) < 5, f"a key on GLO (D, the key was C): the track from {f0[0]:.1f} Hz to {f1[0]:.1f} Hz, {c:+.0f} cents (want +200)")


build()
pitch()
dice()
voices()
overdub()
chance()
wild()
steady()
sway()
storm()
cloud()
markov()
effects()
sounds()
worst()
latch()
transpose()
print("\n" + ("ALL PASSED" if not fails else f"{len(fails)} FAILED"))
sys.exit(1 if fails else 0)
