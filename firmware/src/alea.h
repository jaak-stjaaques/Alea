/* SPDX-License-Identifier: GPL-3.0-only */
/* ALEA's sound: dynamic stochastic synthesis, after Iannis Xenakis's GENDY. Everything here runs in the audio interrupt
 * (or is set up for it by the main loop).
 *
 *   THE WAVE       one cycle of the wave is a handful of POINTS joined by straight lines. Every cycle, each point takes
 *                  a random step: up or down (WILD: how far), and a little earlier or later (SWAY). Each point is kept
 *                  near its home on a sine by two mirrors (WALLS): it bounces off them. WILD at 0: the points stand
 *                  still, a pure tone. Up: it growls, chirps, screams. SWAY far up: the pitch itself wanders.
 *   THE DICE       the steps are thrown with one of six distributions (DICE, on EDIT): UNIFORM, GAUSS,
 *                  CAUCHY (now and then a huge leap), LOGISTIC, ARCSINE (mostly the extremes), EXPONENTIAL.
 *   THE VOICES     up to six (VOICES), each with its own walk, or one with GLIDE (MONO). TONE: a low-pass on them all.
 *   STORM          (SEL held) everything wild while you hold it, and back when you let go.
 *   CLOUD (ARP)    the held keys throw notes around them at random moments: DENSITY, SPREAD, GRAVITY, GRID (0: free
 *                  as rain, 100: on the sixteenths).
 *   MARKOV (SEQ)   three tracks, each its own length and rate. FAITH 100: what you recorded, exactly. Lower: it learns
 *                  which note follows which and improvises with those odds. SIEVE: which steps may sound.
 *   THE EFFECTS    in parallel after the voices: GRAINS (a granular cloud), DRIFT (an echo whose time wanders),
 *                  PAVILION (a large dark hall). CHAOS: how restless all three are.
 *   THE LIMITER    last: a DC blocker and a smooth peak limiter; below it the sound is never bent.
 *
 * Every number is an integer (no FPU): pitches in 1/256 semitone (Q8), levels Q15 (32768 = 1.0). The control rate is a
 * block of 16 frames; the voices and the effects run at the full 44.1 kHz. */
#include "alea_tables.h"

#define SUB 16u
#define Q15 32767
#define NVOI 6u                                 /* the voices */
#define NPT 12u                                 /* the most POINTS a cycle */
#define NTRK 3u                                 /* the MARKOV tracks */
#define TRK_MAX 32u                             /* steps a track */
#define GR_N 32768u                             /* the grains' memory: 0.74 s */
#define NGR 6u                                  /* grains at once */
#define DL_N 65536u                             /* the DRIFT echo: 1.49 s */
#define LIM_T 14000                             /* the limiter turns down what goes over this */
#define LIM_CEIL 16000                          /* and nothing goes over this */

#ifdef DINGHY_HOST
#define POOL
#else
#define POOL __attribute__((section(".pool")))
#endif

static inline int32_t sinq(uint32_t ph)         /* 2^32 a cycle -> -32767..32767 */
{
    uint32_t i = ph >> 22, f = (ph >> 6) & 0xFFFFu;
    int32_t a = sine1k[i], b = sine1k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 16);
}
static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t mul15(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 15); }
static uint32_t rnd_next(uint32_t *s)          /* 0..65535: xorshift (one throw tells nothing of the next) */
{
    uint32_t x = *s ? *s : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x >> 16;
}
static uint32_t isqrt_u32(uint32_t v)
{
    uint32_t r = 0, b = 1u << 30;
    while (b > v) b >>= 2;
    while (b) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}

static uint32_t pitch_inc(int32_t p)            /* a pitch (Q8 semitones) -> the phase step a 44.1 kHz frame */
{
    p = clampi(p, 0, 135 * 256);
    uint32_t oct = (uint32_t)p / 3072u, r = (uint32_t)p - oct * 3072u, i = r >> 2, f = r & 3u;
    uint32_t a = exp2_q30[i], ratio = a + (((exp2_q30[i + 1u] - a) * f) >> 2);
    return (uint32_t)(((uint64_t)INC_NOTE0 * ratio) >> 30) << oct;
}
static uint32_t ratio_q16(int32_t semis_q8)     /* 2^(semis / 12), Q16, for -24 .. +24 semitones */
{
    semis_q8 = clampi(semis_q8, -24 * 256, 24 * 256) + 24 * 256;
    uint32_t oct = (uint32_t)semis_q8 / 3072u, r = (uint32_t)semis_q8 - oct * 3072u;
    return (exp2_q30[r >> 2] >> 16) << oct;     /* (2^-2 .. 2^2, Q16: 16384 .. 262144) */
}
static uint32_t pitch_hz_q8(int32_t p)          /* a pitch -> Hz (Q8) */
{
    p = clampi(p, 0, 127 * 256 + 255);
    uint32_t n = (uint32_t)p >> 8, f = (uint32_t)p & 255u;
    return (uint32_t)(((uint64_t)hz_q8[n] * exp2_q30[f >> 2]) >> 30);
}
static int32_t lpk_at(int32_t p)                /* a cutoff (Q8 pitch) -> a one-pole low-pass's coefficient (Q16) */
{
    p = clampi(p, 0, 136 * 256 - 1);
    uint32_t i = (uint32_t)p >> 6, f = (uint32_t)p & 63u;
    int32_t a = (int32_t)lp_k[i], b = (int32_t)lp_k[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 6);
}

/* ============================================================================ the main loop's settings (published) */
enum { DI_UNIFORM, DI_GAUSS, DI_CAUCHY, DI_LOGISTIC, DI_ARCSINE, DI_EXPO, DICES };
static const char *const dice_names[DICES] = {"UNIFORM", "GAUSS", "CAUCHY", "LOGISTIC", "ARCSINE", "EXPONENTIAL"};
static inline int32_t throw_dice(uint32_t dice, uint32_t *r)
{
    return dist_q15[(dice % DICES) * 256u + (rnd_next(r) >> 8)];
}

enum { LT_WILD, LT_WALLS, LT_PITCH, LT_TONE, LFO_TARGETS };
static const char *const lfo_target_names[LFO_TARGETS] = {"WILD", "WALLS", "PITCH", "TONE"};
enum { LS_SINE, LS_TRIANGLE, LS_SQUARE, LS_RANDOM, LS_WALK, LFO_SHAPES };
static const char *const lfo_shape_names[LFO_SHAPES] = {"SINE", "TRIANGLE", "SQUARE", "RANDOM", "WALK"};

/* the SIEVE: which steps of a track may sound. A step sounds when it falls in any of the residue classes (every M-th
 * step, starting at R): Xenakis's sieves, unions of them. (M 0: none) */
typedef struct { uint8_t m[3], r[3]; } sieve_t;
static const sieve_t sieves[] = {
    {{1, 0, 0}, {0, 0, 0}}, {{2, 0, 0}, {0, 0, 0}}, {{3, 0, 0}, {0, 0, 0}}, {{2, 3, 0}, {0, 0, 0}},
    {{3, 4, 0}, {0, 0, 0}}, {{3, 5, 0}, {0, 0, 0}}, {{3, 4, 0}, {0, 1, 0}}, {{4, 5, 0}, {0, 2, 0}},
    {{5, 7, 0}, {0, 0, 0}}, {{2, 5, 0}, {1, 0, 0}}, {{4, 6, 3}, {0, 1, 2}}, {{5, 3, 7}, {0, 1, 3}},
};
static const char *const sieve_names[] = {"ALL", "2", "3", "2|3", "3|4", "3|5", "3|4+1", "4|5+2", "5|7", "2+1|5",
                                          "4|6+1|3+2", "5|3+1|7+3"};
#define SIEVES (sizeof sieves / sizeof sieves[0])
static int sieve_on(uint32_t sv, uint32_t step)
{
    const sieve_t *s = &sieves[sv % SIEVES];
    for (uint32_t i = 0; i < 3u; i++) if (s->m[i] && step % s->m[i] == s->r[i]) return 1;
    return 0;
}

static volatile int32_t wild_q15 = 6000, walls_q15 = 16000, sway_q15 = 3000;
static volatile uint32_t npoints = 8, dice = DI_GAUSS;
static volatile int32_t tone_q8 = 110 * 256;    /* TONE: the low-pass's cutoff (a pitch, Q8) */
static volatile uint32_t nvoices = NVOI, mono;   /* VOICES: 1 (MONO) .. 6 */
static volatile int32_t glide_k = 65536;        /* MONO's GLIDE: the share of the way a block (Q16; 65536: at once) */
static volatile int32_t atk_step = 4000, dec_fall = 32000, sus_q15 = Q15, rel_fall = 32000;
static volatile int32_t voice_lvl = 13000;
static volatile int32_t gr_amt_q15, dr_amt_q15, pav_amt_q15, chaos_q15;
static volatile uint32_t lfo_inc, lfo_on_now;
static volatile int32_t lfo_depth_q15, lfo_target, lfo_shape;
static volatile int32_t level_q15 = 22000;
static volatile uint32_t fx_bpm = 120;
static volatile uint32_t hold_on, storm_on;

/* for the screen */
static volatile int32_t note_pub = -1;          /* the newest voice's pitch (-1: silent) */
static volatile uint32_t wave_n_pub;            /* its wave as it is now: the points' places (0..255) and heights (Q15) */
static volatile uint8_t wave_x_pub[NPT];
static volatile int16_t wave_y_pub[NPT];
static volatile uint32_t wave_seq_pub;          /* (a new cycle) */
static volatile int32_t voice_pub[NVOI] = {-1, -1, -1, -1, -1, -1}, voice_lev_pub[NVOI];
static volatile int32_t storm_pub;              /* STORM now, Q15 */
static volatile int32_t out_lev_pub, lim_pub = Q15;
static volatile uint32_t lfo_ph_pub;
static volatile int32_t lfo_now_pub;
static volatile int32_t gr_lev_pub, dr_lev_pub, pav_lev_pub;
static volatile uint8_t gr_back_pub[NGR], gr_pitch_pub[NGR], gr_amp_pub[NGR];   /* the grains: how far back, how high, how loud */
static volatile int32_t dr_off_pub;             /* DRIFT: its time's wander now (Q15 of its reach) */

/* ======================================================================================= the notes (queue) */
enum { EV_OFF, EV_ON, EV_ALL_OFF };
typedef struct { uint8_t type, note; int16_t pitch; } nev_t;   /* pitch Q8 (the scale already in it) */
#define NQ 64u
static nev_t nq[NQ];
static volatile uint32_t nq_w, nq_r;
static void ev_send(uint8_t type, uint8_t note, int32_t pitch)   /* (the main loop) */
{
    if (nq_w - nq_r >= NQ) return;
    nev_t e = {type, note, (int16_t)pitch};
    nq[nq_w % NQ] = e;
    nq_w++;
}
static void note_send(uint8_t on, uint8_t note, int32_t pitch, int32_t vel)   /* (on 2 = all off) */
{
    (void)vel;
    ev_send(on == 2u ? EV_ALL_OFF : on ? EV_ON : EV_OFF, note, pitch);
}

/* ============================================================================================== the voices */
typedef struct {
    uint32_t ph, inc;                           /* the cycle: its phase, its step this block */
    uint32_t n;                                 /* its points this cycle */
    int32_t off[NPT], tgt[NPT];                 /* each point: how far from home (Q15), and where it is heading */
    int32_t lw[NPT], lwv[NPT];                  /* each point's length (log2, Q12) and how fast that moves */
    int32_t y[NPT];                             /* this cycle's heights (Q15) */
    uint32_t at[NPT + 1u];                      /* this cycle's points' places (phase) */
    uint32_t rcp[NPT];                          /* 1 / each segment's length (for the straight lines) */
    uint32_t seg;                               /* the segment being played */
    int32_t pw, pwv;                            /* SWAY's wander of the pitch itself (Q8 semitones) and its speed */
    int32_t pitch, target;                      /* Q8 */
    int32_t env, amp, vel_q15;                  /* Q15 */
    int32_t pan_l, pan_r;
    uint32_t rnd, age;
    uint8_t gate, held, note, stage;
    uint8_t every, ct;                          /* the walk every EVERY cycles (high notes: about as often as C4's) */
    int32_t norm;                               /* its level's correction (Q15: 32768 = none) */
    uint8_t steps;                              /* flat steps between the points, not straight lines (ARCSINE, LOGISTIC) */
    uint8_t nc;                                 /* (walks counted: the level every fourth) */
} voice_t;
static voice_t vo[NVOI];
static uint32_t age_ctr;
static int32_t newest = -1;
static int32_t vshare = Q15;                    /* each voice's share of the level (Q15) */
/* (the walk's numbers for this block, the same for every voice: the main loop's, with the LFO and STORM in them) */
static int32_t w_wild, w_walls, w_sway;
static uint32_t w_dice, w_np;

#define INC_C4 25480119u                        /* C4's phase step (261.63 Hz) */
static int32_t home_tab[NPT];                   /* each point's home: on a sine, a little under full (for home_n points) */
static uint32_t home_n;
static int32_t home_of(uint32_t i, uint32_t n)
{
    if (n != home_n) { for (uint32_t k = 0; k < n; k++) home_tab[k] = sinq((0xFFFFFFFFu / n) * k) * 26000 / 32768; home_n = n; }
    return home_tab[i];
}

/* one cycle ends: every point takes its step, then the next cycle's places and lines are laid out */
static void voice_cycle(voice_t *v, int32_t gain_q15)
{
    uint32_t n = w_np < 3u ? 3u : w_np > NPT ? NPT : w_np;
    if (n != v->n) {                            /* (more points: the new ones start at home) */
        for (uint32_t i = v->n; i < n; i++) { v->off[i] = v->tgt[i] = v->lw[i] = v->lwv[i] = 0; }
        v->n = n;
    }
    int32_t wild = mul15(w_wild, gain_q15), walls = w_walls, sway = mul15(w_sway, gain_q15);
    uint32_t d = w_dice;
    /* the heights. Each point has a destination, thrown with the DICE and scaled to its WALLS, and glides toward it;
     * now and then (WILD: how often) a new one is thrown. So the dice decide where the points spend their time, and the
     * wave's whole shape follows them: ARCSINE keeps them at the walls (a hard, square-ish buzz), GAUSS near the sine
     * (soft), CAUCHY almost on it with a rare flight to a wall (a pure tone that cracks), UNIFORM anywhere (hiss).
     * WILD also sets how fast they glide: slow, the shape morphs; fast, it is new every cycle. Low notes have longer
     * cycles, so their chances a cycle are scaled up (gain squared), and every key moves at the same pace. */
    int32_t k = clampi(mul15(mul15(wild, gain_q15), gain_q15), 0, 32767);   /* (gain squared: a chance a cycle, so its
                                                 * pace a second is the same on every key) */
    /* how each dice moves its points, so each sounds its own: UNIFORM snaps anywhere (hiss); GAUSS glides near the sine
     * (breath); CAUCHY sits still and snaps on its rare leaps (cracks); LOGISTIC snaps close by (grit); ARCSINE snaps to
     * the walls (buzz); EXPONENTIAL glides slowly, barely off the sine (shimmer) */
    uint8_t snap = d == DI_UNIFORM || d == DI_ARCSINE || d == DI_CAUCHY || d == DI_LOGISTIC;
    v->steps = k && (d == DI_ARCSINE || d == DI_LOGISTIC);
    int32_t gk = d == DI_EXPO ? k >> 2 : k;
    /* and how often each throws: UNIFORM more (a dense hiss), LOGISTIC far less (it holds, jumps, holds: a stutter) */
    int32_t kr = d == DI_UNIFORM ? clampi(k + (k >> 1), 0, 32767) : d == DI_LOGISTIC ? k / 5 : k;
    /* the sine the points live round shrinks as the WALLS widen: at 40 % the dice and the sine share the sound, at 100 %
     * it is nearly all dice (for the dice that spread the points out) */
    int32_t floor_k = d == DI_GAUSS ? 16384 : d == DI_CAUCHY || d == DI_EXPO ? 27000 : 4767;   /* (the dice that stay
                                                 * near the sine keep it: CAUCHY's cracks and EXPONENTIAL's shimmer
                                                 * are on a tone) */
    int32_t hk = clampi(32767 - mul15(walls, 30000), floor_k, 32767);
    for (uint32_t i = 0; i < n; i++) {
        if (k && (int32_t)(rnd_next(&v->rnd) >> 1) < kr) v->tgt[i] = mul15(throw_dice(d, &v->rnd), walls);
        if (!k) v->tgt[i] = 0;
        int32_t o = v->off[i];
        if (!k) o -= o >> 9;                    /* (WILD at 0: the wave settles back into its sine) */
        else if (d == DI_CAUCHY) { if (v->tgt[i] != o) o = v->tgt[i]; o -= o >> 2; v->tgt[i] = o; }   /* (a crack: out
                                                 * at once, back within a few cycles) */
        else if (snap) o = v->tgt[i];
        else o += mul15(v->tgt[i] - o, gk);
        v->off[i] = clampi(o, -walls, walls);
        v->y[i] = clampi(mul15(home_of(i, n), k ? hk : 32767) + v->off[i], -32767, 32767);
    }
    /* the level: each voice keeps its loudness whatever the dice and the walls do (the points' average size against a
     * sine's: up to twice as loud, or half). Every fourth walk is enough: it follows slowly */
    if (!(++v->nc & 3u)) {
        uint32_t sum = 0;
        for (uint32_t i = 0; i < n; i++) sum += (uint32_t)(v->y[i] < 0 ? -v->y[i] : v->y[i]);
        uint32_t avg = sum / n;
        int32_t t = avg ? (int32_t)(16552u * 32768u / avg) : 65536;   /* (16552: a sine of 26000's average) */
        t = clampi(t, 16384, 65536);
        v->norm += (t - v->norm) >> 2;
    }
    /* the lengths: the same, in log2 (Q12), within +-1.5 octaves at SWAY 100 */
    int32_t lmax = (int32_t)(((int64_t)sway * 6144) >> 15), lvmax = sway >> 3;
    uint32_t sum = 0, len[NPT];
    for (uint32_t i = 0; i < n; i++) {
        if (!sway) { v->lw[i] -= v->lw[i] >> 4; v->lwv[i] = 0; }   /* (SWAY off: back to even, gently) */
        else {
            int32_t lv = clampi(v->lwv[i] + mul15(throw_dice(d, &v->rnd), lvmax), -lvmax, lvmax);
            int32_t l = v->lw[i] + lv;
            if (l > lmax) { l = 2 * lmax - l; lv = -lv; }
            if (l < -lmax) { l = -2 * lmax - l; lv = -lv; }
            v->lwv[i] = lv;
            v->lw[i] = clampi(l, -lmax, lmax);
        }
        int32_t e = v->lw[i] + 8192;            /* 2^(lw), from 1/4 to 4, in 1/1024ths */
        e = clampi(e, 0, 16383);
        uint32_t oct = (uint32_t)e >> 12, fr = ((uint32_t)e & 4095u) * 768u >> 12;
        len[i] = (exp2_q30[fr] >> 22) << oct;   /* (256 .. 4095 x 4) */
        sum += len[i];
    }
    /* the places: each point's share of the cycle */
    uint32_t acc = 0, scale = 0xFFFFFFFFu / (sum ? sum : 1u);
    for (uint32_t i = 0; i < n; i++) { v->at[i] = acc; acc += len[i] * scale; }
    v->at[n] = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t L = (v->at[i + 1u] - v->at[i]) >> 16;
        v->rcp[i] = 0xFFFFFFFFu / (L ? L : 1u);
    }
    v->seg = 0;
    /* SWAY far up: the pitch wanders too (up to +-4 semitones at 100; nothing under 40) */
    int32_t sp = sway > 13107 ? sway - 13107 : 0;
    int32_t q = sp * 1024 / 19661, pmax = q * q / 1024;   /* (Q8: up to 1024, four semitones) */
    if (!pmax) { v->pw -= v->pw >> 3; v->pwv = 0; }
    else {
        int32_t pv = clampi(v->pwv + (throw_dice(d, &v->rnd) * 6 >> 15), -24, 24), p = v->pw + pv;
        if (p > pmax) { p = 2 * pmax - p; pv = -pv; }
        if (p < -pmax) { p = -2 * pmax - p; pv = -pv; }
        v->pwv = pv;
        v->pw = clampi(p, -pmax, pmax);
    }
}

static inline int32_t voice_sample(voice_t *v)   /* one sample: the straight line between this segment's points (or, for
                                                 * ARCSINE and LOGISTIC, a flat step: a hard, bright edge) */
{
    uint32_t ph = v->ph;
    while (v->seg + 1u < v->n && ph >= v->at[v->seg + 1u]) v->seg++;
    if (v->steps) return v->y[v->seg];
    uint32_t s = v->seg, t = ((ph - v->at[s]) >> 16) * v->rcp[s] >> 16;   /* (Q16 along it) */
    int32_t a = v->y[s], b = v->y[s + 1u < v->n ? s + 1u : 0u];
    return a + (((b - a) * (int32_t)((t > 65535u ? 65535u : t) >> 1)) >> 15);   /* (fits 32 bits: 65534 x 32767) */
}

static void voice_start(uint32_t i, uint8_t note, int32_t pitch, int32_t vel, uint8_t legato)
{
    voice_t *v = &vo[i];
    v->note = note;
    v->target = clampi(pitch, 12 * 256, 116 * 256);
    v->vel_q15 = vel;
    if (!legato) {
        if (!mono || glide_k >= 65536 || !v->env) v->pitch = v->target;
        if (!v->rnd) v->rnd = 0x9E3779B9u * (i + 1u);
        v->stage = 0;
        if (!v->env) {                          /* (from silence: a fresh walk, already somewhere between the walls) */
            v->ph = 0xFFFFFFF0u;
            v->n = 0;
            for (uint32_t k = 0; k < NPT; k++) {
                v->off[k] = v->tgt[k] = w_wild ? mul15(throw_dice(w_dice, &v->rnd), w_walls) : 0;
                v->lw[k] = v->lwv[k] = 0;
            }
            v->pw = v->pwv = 0;
            v->norm = 32768;
            voice_cycle(v, Q15);
        }
    }
    v->gate = 1;
    v->held = 0;
    v->age = ++age_ctr;
    newest = (int32_t)i;
}

/* ---- MONO: one voice, the newest key on top of the held ones */
static uint8_t stack[16], stack_n;
static int16_t stack_pitch[128];
static void stack_remove(uint8_t note)
{
    for (uint8_t i = 0; i < stack_n; i++)
        if (stack[i] == note) { for (uint8_t j = i; j + 1u < stack_n; j++) stack[j] = stack[j + 1u]; stack_n--; return; }
}

static void key_on_v(uint8_t note, int32_t pitch, int32_t vel)
{
    note &= 127u;
    if (mono) {
        uint8_t legato = vo[0].gate && vo[0].env > 0;
        stack_remove(note);
        if (stack_n < 16u) stack[stack_n++] = note;
        stack_pitch[note] = (int16_t)pitch;
        voice_start(0, note, pitch, vel, legato);
        return;
    }
    uint32_t nv = nvoices < 1u ? 1u : nvoices > NVOI ? NVOI : nvoices;
    uint32_t pick = nv, oldest = ~0u;
    for (uint32_t i = 0; i < nv; i++)           /* the same note again: that voice */
        if ((vo[i].gate || vo[i].env) && vo[i].note == note) { pick = i; break; }
    if (pick == nv)
        for (uint32_t i = 0; i < nv; i++) if (!vo[i].gate && !vo[i].env) { pick = i; break; }
    if (pick == nv)                             /* none free: the oldest let go, else the oldest */
        for (uint32_t pass = 0; pass < 2u && pick == nv; pass++)
            for (uint32_t i = 0; i < nv; i++)
                if ((pass || !vo[i].gate) && vo[i].age < oldest) { oldest = vo[i].age; pick = i; }
    voice_start(pick, note, pitch, vel, 0);
}
static void key_on(uint8_t note, int32_t pitch) { key_on_v(note, pitch, Q15); }

static void key_off(uint8_t note)
{
    note &= 127u;
    if (mono) {
        uint8_t was_top = stack_n && stack[stack_n - 1u] == note;
        stack_remove(note);
        if (!was_top) return;
        if (stack_n) { uint8_t n = stack[stack_n - 1u]; voice_start(0, n, stack_pitch[n], vo[0].vel_q15, 1); return; }
        if (hold_on) vo[0].held = 1;
        vo[0].gate = 0;
        return;
    }
    for (uint32_t i = 0; i < NVOI; i++)
        if (vo[i].gate && vo[i].note == note) { if (hold_on) vo[i].held = 1; vo[i].gate = 0; }
}

static void keys_all_off(void)
{
    stack_n = 0;
    for (uint32_t i = 0; i < NVOI; i++) { vo[i].gate = 0; vo[i].held = 0; }
}

/* ============================================================================================== the LFO */
static uint32_t lfo_ph, lfo_rnd = 0x1234567u;
static int32_t lfo_hold, lfo_prev_half, lfo_walk, lfo_walkv;
static int32_t lfo_value(uint32_t ph)           /* -32767 .. 32767 */
{
    switch (lfo_shape) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM:
        if ((int32_t)(ph >> 31) != lfo_prev_half) { lfo_prev_half = (int32_t)(ph >> 31); lfo_hold = (int32_t)rnd_next(&lfo_rnd) - 32768; }
        return lfo_hold;
    case LS_WALK: return lfo_walk;
    default: return sinq(ph);
    }
}
static void lfo_walk_block(uint32_t n)          /* WALK: a brownian drift, its speed set by RATE (the mirrors at +-1) */
{
    int32_t sp = (int32_t)((lfo_inc >> 8) * n >> 10);   /* (how far it may move this block) */
    if (sp < 1) sp = 1;
    int32_t v = lfo_walkv + mul15((int32_t)rnd_next(&lfo_rnd) - 32768, sp >> 1);
    v = clampi(v, -sp, sp);
    int32_t w = lfo_walk + v;
    if (w > 32767) { w = 65534 - w; v = -v; }
    if (w < -32767) { w = -65534 - w; v = -v; }
    lfo_walkv = v;
    lfo_walk = clampi(w, -32767, 32767);
}

/* ============================================================================ CLOUD (the ARP) and MARKOV (the SEQ)
 * Both speak in STEPS of the scale (0: the root), so the scale and the key, changed later, move them all. */
static int32_t step_pitch(int32_t step);        /* (the scale: dinghy.c) */
#define HELD_MAX 16u
static struct { int16_t step[HELD_MAX]; uint8_t n; } held_pub;   /* the held keys, as steps (main loop) */
static volatile uint32_t held_seq;
static volatile uint32_t arp_on;
static volatile uint32_t chance_pct = 100;      /* CHANCE (ALGORITHM): the chance a note of the CLOUD or of MARKOV plays */
static volatile int32_t cl_density = 50, cl_spread = 30, cl_gravity = 50, cl_grid = 0;
static uint32_t cl_rnd = 0x2545F491u;
static int32_t cl_wait;                         /* samples to the next note */
static uint32_t cl_grid_pos;                    /* samples since the last sixteenth */
static uint32_t cl_last_clk = ~0u;
#define CL_OFFS 8u
static struct { uint8_t note; uint32_t left; } cl_off[CL_OFFS];
#define CL_HIST 24u                             /* (the screen: the newest notes, their step and their age) */
static volatile int16_t cl_hist_step[CL_HIST];
static volatile uint32_t cl_hist_t[CL_HIST], cl_hist_w, cl_clock;
static volatile int32_t cl_lo_pub, cl_hi_pub;

/* the tracks */
typedef struct {
    uint8_t tok[TRK_MAX];                       /* 0: a rest, else the step + 128 */
    uint8_t n;                                  /* how many recorded */
    uint8_t len, rate, faith, sieve;            /* STEPS, RATE, FAITH 0..100, SIEVE */
    uint8_t played[TRK_MAX];                    /* what each step played last time round (the screen) */
} track_t;
static track_t trk[NTRK] = {{{0}, 0, 16, 5, 80, 0, {0}}, {{0}, 0, 16, 7, 80, 0, {0}}, {{0}, 0, 16, 3, 80, 0, {0}}};   /* (1/8, 1/16, 1/4) */
static const uint8_t arp_div[] = {96, 48, 32, 24, 16, 12, 8, 6, 4, 3};   /* ticks of 24 a quarter */
static const char *const rate_names[] = {"1 BAR", "1/2", "1/2 T", "1/4", "1/4 T", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"};
#define RATES (sizeof arp_div)
static volatile int32_t trk_step_pub[NTRK] = {-1, -1, -1};
static uint32_t trk_last[NTRK] = {~0u, ~0u, ~0u}, trk_gate[NTRK], trk_rnd = 0x51ED27u;
static uint8_t trk_on[NTRK], trk_prev[NTRK];
static volatile uint32_t rec_live, rec_track;   /* (the main loop) REC with PLAY running: overdub. The track goes on
                                                 * playing; each note played goes into the nearest step, nothing else
                                                 * changes; rec_erase (SEL held): the steps passed are cleared */
static volatile uint32_t rec_erase;
static volatile uint32_t trk_frac_pub[NTRK];     /* how far into its step each track is (0..255) */
static int32_t trk_skip[NTRK] = {-1, -1, -1};    /* a step just recorded ahead of the playhead: not played again on
                                                 * arrival (it was heard as it was played) */
static volatile uint32_t rec_step;              /* REC with PLAY stopped: notes go one after another */
#define TRK_NOTE(t) ((uint8_t)(125u + (t)))     /* (each track one voice of its own: a note number nothing else uses) */

#define REC_REST (-9999)                        /* (rec_note: a rest) */
static void rec_note(int32_t step)              /* a note played or thrown while REC: into the track */
{
    track_t *t = &trk[rec_track % NTRK];
    uint8_t tk = step == REC_REST ? 0 : (uint8_t)clampi(step + 128, 1, 255);
    if (rec_live) {
        uint32_t tn = rec_track % NTRK;
        int32_t s = trk_step_pub[tn], len = t->len ? t->len : 1;
        if (s < 0) return;
        if (trk_frac_pub[tn] >= 128u) { s = (s + 1) % len; trk_skip[tn] = s; }   /* (nearer the next step: that one) */
        if (s < TRK_MAX) {
            t->tok[s] = tk;
            if (t->n <= s) { for (int32_t i = t->n; i < s; i++) t->tok[i] = 0; t->n = (uint8_t)(s + 1); }
        }
        return;
    }
    if (rec_step && t->n < TRK_MAX) { t->tok[t->n] = tk; t->n++; t->len = t->n; }
}

static int32_t cloud_mean(void) { return 88200 * 64 / (64 + cl_density * cl_density / 4); }   /* 0.5 .. 20 a second */
static void cloud_fire(void)
{
    uint8_t n = held_pub.n;
    if (!n) return;
    if (rnd_next(&cl_rnd) % 100u >= chance_pct) return;   /* CHANCE: this one stays silent */
    int32_t base = held_pub.step[rnd_next(&cl_rnd) % n];
    int32_t sp = cl_spread * 35;                /* (Q8 of steps: SPREAD 100: most within an octave, a few two) */
    int32_t off = (throw_dice(DI_GAUSS, &cl_rnd) * sp) >> 15;
    off += (cl_gravity - 50) * 2048 / 50;       /* GRAVITY: down or up by up to 8 steps (Q8) */
    int32_t step = base + ((off + (off >= 0 ? 128 : -128)) / 256);
    int32_t p = step_pitch(step);
    uint8_t note = (uint8_t)clampi((p + 128) >> 8, 0, 119);
    int32_t vel = 18000 + (int32_t)(rnd_next(&cl_rnd) * 14767u >> 16);
    key_on_v(note, p, vel);
    /* its length: most of the way to the next note on average, within 30 ms .. 0.5 s */
    int32_t mean = cloud_mean();
    uint32_t len = (uint32_t)clampi(mean * 3 / 4, 1323, 22050);
    uint32_t k = 0;
    for (; k < CL_OFFS; k++) if (!cl_off[k].left) break;
    if (k == CL_OFFS) { k = 0; key_off(cl_off[0].note); }
    cl_off[k].note = note;
    cl_off[k].left = len;
    uint32_t w = cl_hist_w % CL_HIST;
    cl_hist_step[w] = (int16_t)step;
    cl_hist_t[w] = cl_clock;
    cl_hist_w++;
    if (rec_live || rec_step) rec_note(step);
}

static void cloud_block(uint32_t n)
{
    uint32_t bpm = fx_bpm ? fx_bpm : 120u, g = 661500u / bpm;   /* (a sixteenth: 44100 x 15 / bpm) */
    cl_clock += n;
    if (clk_run) {                              /* (the sixteenths of the clock, when it runs) */
        uint32_t t = clk_tick / 6u;
        if (t != cl_last_clk) { cl_last_clk = t; cl_grid_pos = 0; } else cl_grid_pos += n;
    } else { cl_last_clk = ~0u; cl_grid_pos += n; if (cl_grid_pos >= g) cl_grid_pos -= g; }
    if (cl_grid_pos > 4u * g) cl_grid_pos = 0;
    for (uint32_t k = 0; k < CL_OFFS; k++)
        if (cl_off[k].left) { if (cl_off[k].left > n) cl_off[k].left -= n; else { cl_off[k].left = 0; key_off(cl_off[k].note); } }
    static uint8_t had;
    uint8_t on = arp_on && held_pub.n;
    if (on && !had) cl_wait = 0;                /* (the first note at once) */
    had = on;
    if (!on) return;
    cl_wait -= (int32_t)n;
    if (cl_wait > 0) return;
    cloud_fire();
    /* the wait to the next one: a Poisson stream (DENSITY: 0.5 .. ~22 a second), GRID: snapped to the sixteenths, or not */
    int32_t mean = cloud_mean();                /* (samples) */
    int32_t w = (int32_t)(((int64_t)mean * expo_q12[rnd_next(&cl_rnd) >> 8]) >> 12);
    if (w < 441) w = 441;
    if ((int32_t)(rnd_next(&cl_rnd) % 100u) < cl_grid) {
        uint32_t at = cl_grid_pos + (uint32_t)w, k = (at + g - 1u) / g;
        if (!k) k = 1;
        w = (int32_t)(k * g - cl_grid_pos);
        if (w < (int32_t)(g / 2u)) w += (int32_t)g;
    }
    cl_wait = w;
}

static void markov_block(uint32_t n)
{
    uint32_t bpm = fx_bpm ? fx_bpm : 120u;
    for (uint32_t t = 0; t < NTRK; t++) {
        track_t *tr = &trk[t];
        if (trk_on[t]) { if (trk_gate[t] > n) trk_gate[t] -= n; else { key_off(TRK_NOTE(t)); trk_on[t] = 0; } }
        uint32_t len = tr->len ? tr->len : 1u;
        if (!clk_run || (!tr->n && !(rec_live && rec_track == t))) {
            if (trk_on[t]) { key_off(TRK_NOTE(t)); trk_on[t] = 0; }
            trk_step_pub[t] = -1;
            trk_last[t] = ~0u;
            continue;
        }
        uint32_t per = arp_div[tr->rate % RATES], abs = clk_tick / per;
        trk_frac_pub[t] = (clk_tick % per) * 256u / per;
        if (abs == trk_last[t]) continue;
        trk_last[t] = abs;
        uint32_t s = abs % len;
        trk_step_pub[t] = (int32_t)s;
        if (trk_on[t]) { key_off(TRK_NOTE(t)); trk_on[t] = 0; }
        if (rec_live && rec_track == t && rec_erase) {   /* (SEL held while recording: this step erased) */
            if (s < tr->n) tr->tok[s] = 0;
            tr->played[s] = 0;
            trk_prev[t] = 0;
            continue;
        }
        if (trk_skip[t] == (int32_t)s) {         /* (just recorded, and heard: not again this time) */
            trk_skip[t] = -1;
            tr->played[s] = tr->tok[s];
            trk_prev[t] = tr->tok[s];
            continue;
        }
        /* FAITH: the step as recorded, or what the recording's habits say follows the last note */
        uint8_t rec = s < tr->n ? tr->tok[s] : 0, tk = rec;
        if (rnd_next(&trk_rnd) % 100u >= tr->faith && tr->n) {
            uint8_t cand[TRK_MAX], nc = 0;
            for (uint32_t i = 0; i < tr->n; i++)
                if (tr->tok[i] == trk_prev[t]) cand[nc++] = tr->tok[(i + 1u) % tr->n];
            if (!nc) for (uint32_t i = 0; i < tr->n; i++) cand[nc++] = tr->tok[i];
            tk = cand[rnd_next(&trk_rnd) % nc];
        }
        trk_prev[t] = tk;
        if (!sieve_on(tr->sieve, s)) tk = 0;    /* SIEVE: this step may not sound */
        if (tk && rnd_next(&trk_rnd) % 100u >= chance_pct) tk = 0;   /* CHANCE: nor this one, this time */
        tr->played[s] = tk;
        if (!tk) continue;
        int32_t p = step_pitch((int32_t)tk - 128);
        key_on_v(TRK_NOTE(t), p, 28000);
        trk_on[t] = 1;
        trk_gate[t] = 110250u * per / bpm * 3u / 5u;   /* (60 % of the step) */
    }
}

/* ============================================================================================== the effects */
/* GRAINS: the voices go into a short memory; little windowed pieces of it are read back, each from somewhere a little
 * in the past, at its own pitch, somewhere between left and right */
static int16_t gr_buf[GR_N] POOL;
static uint32_t gr_w;
static struct { uint32_t pos, inc, wpos, wstep; int32_t pl, pr, amp; uint8_t on; } gr[NGR];
static int32_t gr_wait;
static uint32_t gr_rnd = 0x7F4A7C15u;
static void grain_start(int32_t chaos, int32_t gain)
{
    uint32_t k = 0;
    for (; k < NGR; k++) if (!gr[k].on) break;
    if (k == NGR) return;
    uint32_t len = 1323u + (rnd_next(&gr_rnd) * (2646u + (uint32_t)chaos * 3969u / 32767u) >> 16);   /* 30 .. 120 ms (CHAOS: up to 210) */
    int32_t semis = mul15(throw_dice(DI_GAUSS, &gr_rnd), chaos) * 7 * 256 >> 15;   /* (CHAOS: up to about a fifth away) */
    if (chaos > 16384 && rnd_next(&gr_rnd) < (uint32_t)(chaos - 16384) * 2u) semis += rnd_next(&gr_rnd) & 1u ? 3072 : -3072;
    semis = clampi(semis, -24 * 256, 12 * 256);
    uint32_t inc = ratio_q16(semis);
    uint32_t span = len * (inc >> 8) >> 8;      /* (how much of the memory it reads: up to 2 x 210 ms) */
    uint32_t lo = span + 441u, hi = GR_N - len - 64u;   /* (behind the writing, and never overwritten while it plays) */
    uint32_t extra = 8820u + (uint32_t)chaos * 20000u / 32767u;   /* (from up to 0.2 s back; CHAOS: up to 0.65) */
    if (lo + extra > hi) extra = hi > lo ? hi - lo : 0u;
    uint32_t back = lo + (rnd_next(&gr_rnd) * extra >> 16);
    gr[k].pos = (gr_w - back) << 15;            /* (Q15 places: the index is masked, so the top bits may go) */
    gr[k].inc = inc >> 1;
    gr[k].wpos = 0;
    gr[k].wstep = (256u << 16) / len;
    int32_t p = mul15((int32_t)rnd_next(&gr_rnd) - 32768, 16000 + chaos / 2);
    gr[k].pl = p > 0 ? Q15 - p : Q15;
    gr[k].pr = p < 0 ? Q15 + p : Q15;
    gr[k].amp = gain;
    gr[k].on = 1;
    gr_amp_pub[k] = 0;
    gr_back_pub[k] = (uint8_t)(back * 255u / GR_N);
    gr_pitch_pub[k] = (uint8_t)clampi(128 + semis / 64, 0, 255);
}

/* DRIFT: an echo (a dotted eighth at the tempo) whose time takes a slow random walk: its repeats bend and smear */
static int16_t dl_buf[DL_N] POOL;
static uint32_t dl_w;
static int32_t dl_off, dl_offv, dl_lp, dl_len_q8;
static uint32_t dl_rnd = 0x3C6EF372u;

/* PAVILION: a large dark hall at half the rate (it rolls off long before 11 kHz): four combs and two allpasses a side;
 * CHAOS sets the combs' lengths wandering a little */
#define RV_C 4u
static const uint16_t rv_comb_len[RV_C] = {1601, 1703, 1478, 1806};   /* (half-rate samples: 73 .. 82 ms) */
static const uint16_t rv_ap_len[4] = {278, 220, 289, 168};
static int16_t rv_comb[RV_C][2048] POOL;
static int16_t rv_ap[4][512] POOL;
static uint32_t rv_w, rv_half;
static int32_t rv_lp[RV_C], rv_mod[RV_C], rv_modv[RV_C];
static int32_t rv_in_prev, rv_out[2], rv_out_prev[2];
static uint32_t rv_rnd = 0xDEADBEEFu;
static inline int32_t allpass(uint32_t i, int32_t x)
{
    uint32_t L = rv_ap_len[i];
    int32_t d = rv_ap[i][(rv_w - L) & 511u];
    int32_t v = x + (d >> 1);
    rv_ap[i][rv_w & 511u] = (int16_t)clampi(v, -32767, 32767);
    return d - (v >> 1);
}

/* ================================================================================================ the block */
static int32_t out_dc[2], lim_env;
static int32_t storm_s;                         /* STORM now, gliding (Q15) */
static int32_t tone_l[2], tone_m[2];            /* TONE: two one-poles a side */
static uint32_t prev_hold;

static void alea_block(int32_t *out, uint32_t frames)
{
    /* ---- the events from the main loop */
    while (nq_r != nq_w) {
        nev_t e = nq[nq_r % NQ];
        nq_r++;
        switch (e.type) {
        case EV_ON: key_on(e.note, e.pitch); break;
        case EV_OFF: key_off(e.note); break;
        default: keys_all_off(); break;
        }
    }
    if (prev_hold && !hold_on)                  /* HOLD let go: the notes it kept end */
        for (uint32_t i = 0; i < NVOI; i++) if (vo[i].held) { vo[i].held = 0; vo[i].gate = 0; }
    prev_hold = hold_on;

    for (uint32_t b = 0; b < frames; b += SUB) {
        uint32_t n = frames - b < SUB ? frames - b : SUB;
        cloud_block(n);
        markov_block(n);

        /* ---- the LFO */
        lfo_ph += lfo_inc * n;
        lfo_ph_pub = lfo_ph;
        lfo_walk_block(n);
        int32_t lfo = lfo_on_now ? mul15(lfo_value(lfo_ph), lfo_depth_q15) : 0;
        lfo_now_pub = lfo_value(lfo_ph);
        int32_t l_wild = 0, l_walls = 0, l_pitch = 0, l_tone = 0;
        switch (lfo_target) {
        case LT_WILD: l_wild = lfo / 2; break;
        case LT_WALLS: l_walls = lfo / 2; break;
        case LT_PITCH: l_pitch = (lfo * 2 * 256) >> 15; break;      /* (two semitones either way) */
        default: l_tone = (lfo * 36 * 256) >> 15; break;            /* (three octaves either way) */
        }

        /* ---- STORM: while SEL is held, everything wild (it comes in over half a second, and goes the same way) */
        storm_s += ((storm_on ? Q15 : 0) - storm_s) >> 7;
        storm_pub = storm_s;
        w_wild = clampi(wild_q15 + l_wild, 0, Q15);
        w_walls = clampi(walls_q15 + l_walls, 0, 52000);
        w_sway = sway_q15;
        w_wild += mul15(Q15 - w_wild, storm_s);
        w_walls += mul15(48000 - w_walls > 0 ? 48000 - w_walls : 0, storm_s);
        w_sway += mul15(24000 - w_sway > 0 ? 24000 - w_sway : 0, storm_s);
        w_dice = dice;
        w_np = npoints;

        /* ---- the voices: envelope, glide, the step this block */
        uint32_t nv = mono ? 1u : nvoices < 1u ? 1u : nvoices > NVOI ? NVOI : nvoices;
        {
            static const int32_t share[NVOI + 1u] = {Q15, Q15, 23170, 18919, 16384, 14654, 13377};   /* 1 / sqrt(n) */
            uint32_t on = 0;
            for (uint32_t i = 0; i < nv; i++) on += vo[i].gate || vo[i].held || vo[i].env > 0;
            vshare += (share[on] - vshare) >> 5;
        }
        int32_t amp0[NVOI], astep[NVOI];
        int32_t gain[NVOI];
        for (uint32_t i = 0; i < NVOI; i++) {
            voice_t *v = &vo[i];
            if (i >= nv) { v->gate = 0; v->held = 0; v->env = 0; }
            if (v->gate || v->held) {
                if (!v->stage) { v->env += atk_step; if (v->env >= Q15) { v->env = Q15; v->stage = 1; } }
                else v->env = sus_q15 + mul15(v->env - sus_q15, dec_fall);
            } else { v->env = mul15(v->env, rel_fall); if (v->env < 24) v->env = 0; }
            if (glide_k >= 65536 || !mono) v->pitch = v->target;
            else { int32_t d = v->target - v->pitch; int32_t st = (int32_t)(((int64_t)d * glide_k) >> 16); v->pitch += st ? st : d > 0 ? 1 : d < 0 ? -1 : 0; }
            v->inc = pitch_inc(v->pitch + v->pw + l_pitch);
            /* the walk: on high notes every few cycles, about as often as C4's (the same pace, and the same work, on every
             * key); and each step scaled by sqrt(C4 / its rate), so low notes are not tamer nor high ones wilder */
            uint32_t ev = (v->inc + INC_C4 / 2u) / INC_C4;
            v->every = (uint8_t)(ev < 1u ? 1u : ev > 32u ? 32u : ev);
            uint32_t r = (INC_C4 << 6) / ((v->inc >> 2) ? (v->inc >> 2) : 1u) * v->every;   /* (Q8; no 64-bit division) */
            if (r > 1023u) r = 1023u;
            gain[i] = (int32_t)clampi((int32_t)isqrt_u32(r << 22), 4000, 98000);
            int32_t a = mul15(mul15(mul15(v->env, voice_lvl), vshare), v->vel_q15);
            a = (int32_t)(((int64_t)a * (v->norm ? v->norm : 32768)) >> 15);   /* (once a block) */
            amp0[i] = v->amp;
            astep[i] = (a - v->amp) / (int32_t)SUB;
            v->amp = a;
            v->pan_l = 32767 - (int32_t)i * 1800;   /* (a little apart: voices 1, 3, 5 left of the others) */
            v->pan_r = 32767 - (int32_t)(NVOI - 1u - i) * 1800;
            voice_pub[i] = v->env > 300 ? v->pitch : -1;
            voice_lev_pub[i] = v->env;
        }
        int32_t nw = newest;
        note_pub = nw >= 0 && vo[nw].env > 300 ? vo[nw].pitch : -1;
        int32_t tk2 = lpk_at(tone_q8 + l_tone) >> 1;   /* (Q15) */

        /* ---- the effects' numbers for this block */
        int32_t chaos = chaos_q15, gamt = gr_amt_q15, damt = dr_amt_q15, pamt = pav_amt_q15;
        /* GRAINS: 2 .. 30 a second, each quieter the more of them overlap */
        int32_t gmix = gamt * 3 / 4, ggain = 0;
        if (gamt) {
            int32_t rate10 = 20 + gamt * 280 / 32767;   /* (a second, x10) */
            uint32_t ov = (uint32_t)rate10 * 192u / 100u;   /* (grains overlapping, Q8: a second's worth x 75 ms) */
            ggain = (int32_t)(32767u * 256u / isqrt_u32((256u + ov) << 8));   /* (1 / sqrt(1 + overlap)) */
            gr_wait -= (int32_t)n;
            if (gr_wait <= 0) {
                grain_start(chaos, mul15(ggain, gmix));
                int32_t mean = 441000 / rate10;
                gr_wait = (int32_t)(((int64_t)mean * expo_q12[rnd_next(&gr_rnd) >> 8]) >> 12);
                if (chaos < 8000) gr_wait = (gr_wait + mean * 3) / 4;   /* (tame: more even) */
            }
        }
        /* DRIFT: the time's walk (CHAOS: how far, up to a third of the time, and how fast) */
        uint32_t base = 1984500u / (fx_bpm ? fx_bpm : 120u);   /* (a dotted eighth: 44100 x 45 / bpm) */
        while (base + base / 2u > DL_N - 600u) base >>= 1;   /* (its longest wander still fits) */
        int32_t reach = (int32_t)((uint64_t)base * (uint32_t)mul15(chaos, chaos) >> 16);   /* (samples) */
        {
            int32_t sp = 2 + (chaos >> 9);
            int32_t v = clampi(dl_offv + (throw_dice(DI_GAUSS, &dl_rnd) * sp >> 15), -sp * 4, sp * 4);
            int32_t o = dl_off + v;
            int32_t lim = reach << 8;
            if (o > lim) { o = 2 * lim - o; v = -v; }
            if (o < -lim) { o = -2 * lim - o; v = -v; }
            dl_offv = v - (v >> 7);
            dl_off = clampi(o, -lim, lim);
            if (!reach) dl_off -= dl_off >> 6;
        }
        int32_t tgt = (int32_t)(base << 8) + dl_off;
        dl_len_q8 += (tgt - dl_len_q8) >> 4;
        if (dl_len_q8 < 256 * 64) dl_len_q8 = 256 * 64;
        dr_off_pub = reach ? (dl_off >> 8) * 32767 / reach : 0;
        int32_t dfb = 8000 + mul15(damt, 15000), dmix = mul15(damt, 22000);
        /* PAVILION */
        int32_t rfb = 30200, rdamp = 17000;
        int32_t rmix = mul15(pamt, 30000);
        {
            int32_t mr = (chaos >> 10) * 256;    /* (how far the combs wander: up to 32 half-rate samples, Q8) */
            for (uint32_t c = 0; c < RV_C; c++) {
                int32_t v = clampi(rv_modv[c] + (throw_dice(DI_GAUSS, &rv_rnd) >> 9), -200, 200);
                int32_t m = rv_mod[c] + v;
                if (m > mr) { m = 2 * mr - m; v = -v; }
                if (m < -mr) { m = -2 * mr - m; v = -v; }
                rv_modv[c] = v;
                rv_mod[c] = clampi(m, -mr, mr);
            }
        }
        int32_t lvl = level_q15;

        int32_t gpk = 0, dpk = 0, rpk = 0;
        for (uint32_t s = 0; s < n; s++) {
            /* the voices */
            int32_t dl = 0, dr = 0;
            for (uint32_t i = 0; i < nv; i++) {
                voice_t *v = &vo[i];
                if (!v->amp && !amp0[i]) continue;
                uint32_t old = v->ph;
                v->ph += v->inc;
                if (v->ph < old && ++v->ct < v->every) v->seg = 0;   /* (a cycle with no walk: the same wave again) */
                else if (v->ph < old) { v->ct = 0; voice_cycle(v, gain[i]); if ((int32_t)i == nw) {   /* (the screen) */
                    uint32_t k = 0;
                    for (; k < v->n; k++) { wave_x_pub[k] = (uint8_t)(v->at[k] >> 24); wave_y_pub[k] = (int16_t)v->y[k]; }
                    wave_n_pub = v->n;
                    wave_seq_pub++;
                } }
                int32_t y = voice_sample(v);
                int32_t a = amp0[i] + astep[i] * (int32_t)s;
                y = (y * (a >> 1)) >> 14;
                dl += (y * v->pan_l) >> 15;
                dr += (y * v->pan_r) >> 15;
            }
            /* TONE */
            tone_l[0] += ((dl - tone_l[0]) >> 1) * tk2 >> 14;   /* (32 bits: halves on both sides) */
            tone_m[0] += ((tone_l[0] - tone_m[0]) >> 1) * tk2 >> 14;
            tone_l[1] += ((dr - tone_l[1]) >> 1) * tk2 >> 14;
            tone_m[1] += ((tone_l[1] - tone_m[1]) >> 1) * tk2 >> 14;
            dl = tone_m[0];
            dr = tone_m[1];
            int32_t mono_in = (dl + dr) >> 1;

            /* GRAINS */
            gr_buf[gr_w & (GR_N - 1u)] = (int16_t)clampi(mono_in, -32767, 32767);
            gr_w++;
            int32_t gl = 0, grr = 0;
            if (gamt || gr[0].on || gr[1].on) {
                for (uint32_t k = 0; k < NGR; k++) {
                    if (!gr[k].on) continue;
                    uint32_t p = gr[k].pos, i0 = (p >> 15) & (GR_N - 1u), f = (p >> 7) & 255u;
                    int32_t a0 = gr_buf[i0], a1 = gr_buf[(i0 + 1u) & (GR_N - 1u)];
                    int32_t x = a0 + (((a1 - a0) * (int32_t)f) >> 8);
                    uint32_t wi = gr[k].wpos >> 16;
                    if (wi >= 256u) { gr[k].on = 0; continue; }
                    int32_t w = hann_q15[wi];
                    x = mul15(mul15(x, w), gr[k].amp);
                    gl += mul15(x, gr[k].pl);
                    grr += mul15(x, gr[k].pr);
                    gr[k].pos = p + gr[k].inc;
                    gr[k].wpos += gr[k].wstep;
                    if ((uint8_t)(w >> 8) > gr_amp_pub[k]) gr_amp_pub[k] = (uint8_t)(w >> 8);   /* (its peak: it fades after) */
                }
                int32_t ag = gl < 0 ? -gl : gl;
                if (ag > gpk) gpk = ag;
            }
            /* DRIFT */
            int32_t el = 0, er = 0;
            if (damt || dl_lp) {
                uint32_t rp = (dl_w << 8) - (uint32_t)dl_len_q8, i0 = (rp >> 8) & (DL_N - 1u), fr = rp & 255u;
                int32_t a0 = dl_buf[i0], a1 = dl_buf[(i0 + 1u) & (DL_N - 1u)];
                int32_t e = (a0 + (((a1 - a0) * (int32_t)fr) >> 8)) * 2;
                dl_lp += (e - dl_lp) >> 2;      /* (dark: each repeat a little duller) */
                uint32_t rp2 = rp - (uint32_t)(dl_len_q8 >> 4);   /* (the right side a little later: width) */
                int32_t e2 = dl_buf[(rp2 >> 8) & (DL_N - 1u)] * 2;
                int32_t in = damt ? mono_in : 0;
                dl_buf[dl_w & (DL_N - 1u)] = (int16_t)clampi((in + mul15(dl_lp, dfb)) >> 1, -32767, 32767);
                el = mul15(dl_lp, dmix);
                er = mul15((dl_lp + e2) >> 1, dmix);
                int32_t ad = el < 0 ? -el : el;
                if (ad > dpk) dpk = ad;
            } else dl_buf[dl_w & (DL_N - 1u)] = 0;
            dl_w++;
            /* PAVILION, every other sample (read in between: the two last outputs averaged) */
            int32_t rl = 0, rr = 0;
            if (pamt || rv_lp[0] || rv_lp[1]) {
                if (rv_half) {
                    int32_t rin = pamt ? ((mono_in + rv_in_prev) >> 3) : 0, racc = 0;
                    for (uint32_t c = 0; c < RV_C; c++) {
                        int32_t d = rv_comb[c][(rv_w - rv_comb_len[c] - (uint32_t)(rv_mod[c] >> 8)) & 2047u];   /* (whole
                                                 * samples: the wander moves a sample at a time, unheard in the tail) */
                        rv_lp[c] += (int32_t)(((int64_t)(d - rv_lp[c]) * (Q15 - rdamp)) >> 15);
                        rv_comb[c][rv_w & 2047u] = (int16_t)clampi(rin + mul15(rv_lp[c], rfb), -32767, 32767);
                        racc += d;
                    }
                    racc >>= 1;
                    rv_out_prev[0] = rv_out[0];
                    rv_out_prev[1] = rv_out[1];
                    rv_out[0] = allpass(1, allpass(0, racc));
                    rv_out[1] = allpass(3, allpass(2, racc));
                    rv_w++;
                    rl = (rv_out[0] + rv_out_prev[0]) >> 1;
                    rr = (rv_out[1] + rv_out_prev[1]) >> 1;
                } else { rv_in_prev = mono_in; rl = rv_out[0]; rr = rv_out[1]; }
                rv_half ^= 1u;
                rl = mul15(rl, rmix) * 2;
                rr = mul15(rr, rmix) * 2;
                int32_t ar = rl < 0 ? -rl : rl;
                if (ar > rpk) rpk = ar;
            }

            int32_t o[2];
            o[0] = dl + gl + el + rl;
            o[1] = dr + grr + er + rr;
            int32_t pk = 0;
            for (uint32_t c = 0; c < 2u; c++) {
                o[c] = mul15(o[c], lvl);
                out_dc[c] += o[c] - (out_dc[c] >> 9);
                o[c] -= out_dc[c] >> 9;
                int32_t a = o[c] < 0 ? -o[c] : o[c];
                if (a > pk) pk = a;
            }
            /* the limiter: its gain moves smoothly (a fraction of a ms down, 200 ms back up), so below LIM_T the sound
             * passes untouched, and above it is turned down, not bent */
            if (pk > lim_env) lim_env += (pk - lim_env) >> 3; else lim_env -= lim_env >> 13;
            int32_t lg = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
            for (uint32_t c = 0; c < 2u; c++) {
                int32_t v = mul15(o[c], lg);
                out[2u * (b + s) + c] += clampi(v, -LIM_CEIL, LIM_CEIL);
            }
        }
        /* ---- once a block: the screen's numbers */
        gr_lev_pub = gpk > gr_lev_pub ? gpk : gr_lev_pub - (gr_lev_pub >> 5);
        dr_lev_pub = dpk > dr_lev_pub ? dpk : dr_lev_pub - (dr_lev_pub >> 5);
        pav_lev_pub = rpk > pav_lev_pub ? rpk : pav_lev_pub - (pav_lev_pub >> 5);
        static uint32_t win;
        win += n;
        if (win >= 2048u) {
            win = 0;
            for (uint32_t k = 0; k < NGR; k++) if (!gr[k].on) gr_amp_pub[k] = (uint8_t)(gr_amp_pub[k] * 3u / 4u);   /* (the
                                                 * screen: a grain's dot fades for a third of a second after it ends) */
            out_lev_pub = lim_env;
            lim_pub = lim_env > LIM_T ? (int32_t)((uint32_t)LIM_T * 32768u / (uint32_t)lim_env) : Q15;
        }
    }
}
