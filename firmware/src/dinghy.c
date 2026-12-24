/* SPDX-License-Identifier: GPL-3.0-only */
/* ALEA: an FM-1 firmware on Dinghy. Dynamic stochastic synthesis, after Iannis Xenakis: one cycle of the wave is a
 * handful of points, and every cycle each point takes a random step. Still points: a pure tone; wild ones: growls,
 * chirps, screams. The ARP is a CLOUD of notes thrown round the held keys; the SEQ is MARKOV, three tracks that learn
 * which note follows which and improvise with those odds. Then three effects in parallel: GRAINS, DRIFT, PAVILION.
 * The scale comes last.
 *
 *   HOME  WILD, WALLS, POINTS, SWAY (the wave's walk)
 *   EDIT  DICE (the distribution the steps are thrown with), TONE, VOICES (1 .. 6), GLIDE
 *   ENV   ATTACK, DECAY, SUSTAIN, RELEASE
 *   FX    GRAINS, DRIFT, PAVILION, CHAOS (how restless all three are)
 *   LFO   TARGET, RATE, DEPTH, SHAPE (WALK: a random walk). LFO again: on / off
 *   ARP   CLOUD: DENSITY, SPREAD, GRAVITY, GRID. ARP again: on / off, hold: LATCH
 *   SEQ   MARKOV, three tracks (SELECT picks one): FAITH, SIEVE, STEPS, RATE. Hold SEQ: clear the track
 *   GLO   KEY, SCALE, TEMPO, PURE (GLO again: CONCERT, MIDI CH, SYNC)
 *   SEL   tap: HOLD (the notes go on; tap again to let them go). Hold it: STORM (everything wild while you hold it)
 *   SELECT the track.  ALGORITHM: CHANCE (how many of the CLOUD's and MARKOV's notes play).  PRESETS the sounds.
 *   SAVE into a USER slot
 *
 * The files: alea.h (the voices, CLOUD, MARKOV, the effects, the limiter; the audio interrupt), scale.h (the scales),
 * this file (the keys, the sounds, the pages). platform.c and the kit_*.h are Dinghy's. */
#include <stdint.h>
#define APP_NAME "ALEA"
static void app_idle(void);
static void clock_rt(uint32_t st);
#define LCD_IDLE app_idle                       /* while the screen's DMA runs: MIDI in */
#define MIDI_RT_HOOK(st) clock_rt(st)           /* clock and transport as they arrive: kit_clock.h */
#define LCD_MIRROR 1                            /* FM-1 Mirror: kit_mirror.h */
#define CV_MAX (240u * 150u)
#define BACKUP_TAG0 'A'
#define BACKUP_TAG1 'L'
#include "platform.c"
#if BOARD_SMK37
#include "smk_wheel.h"
#endif

#include "kit_clock.h"
#include "alea.h"
#include "scale.h"

static void live_note(uint32_t on, uint32_t note, uint32_t vel);
static void live_panic(void);
static void midi_program(uint32_t p);
static void midi_cc(uint32_t n, uint32_t v);
#define MIDI_NOTE(on, note, vel) live_note(on, note, vel)
#define MIDI_PANIC() live_panic()
#define MIDI_PROGRAM(p) midi_program(p)
#define MIDI_CC(n, v) midi_cc(n, v)
#include "kit_midi.h"

static void app_audio(int32_t *out, uint32_t frames)
{
    clock_audio(frames);
    alea_block(out, frames);
    int32_t vol = midi_vol_q15();
    for (uint32_t i = 0; i < 2u * frames; i++) out[i] = (out[i] * (vol >> 2)) >> 13;
}

#include "kit_mirror.h"
#define BACKUP_STOP() (live_panic(), clock_stop())
#include "kit_backup.h"

/* ---------------------------------------------------------------------------------------------- settings
 * How you play, not the sound: the key, the scale, the tempo... SAVE keeps them with the MIDI settings. */
#define LONG_MS 700u
#define PUSH_MS 250u                            /* SEL held this long: STORM */
#define SET_VER 1u
static struct {
    uint8_t ver, ch, sync_int, tempo, key, scale, pure, pad0;
    int8_t octave, concert;                     /* OCT- / OCT+; CONCERT: the whole instrument, in cents */
    uint8_t pad[2];
} set = {SET_VER, 0, 0, 100, 0, 4, 0, 0, 0, 0, {0, 0}};

static char *put_num(char *p, int32_t v, int sign)
{
    char tmp[12];
    uint32_t n = 0, u = (uint32_t)(v < 0 ? -v : v);
    if (v < 0) *p++ = '-';
    else if (sign && v > 0) *p++ = '+';
    do { tmp[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}

static char *put_str(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static const char *const pc_names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* PURE: each degree of the key as a pure interval against the tonic (5-limit; the minor 7th 9:5), in cents */
static const int8_t pure_cents[12] = {0, 12, 4, 16, -14, -2, -10, 2, 14, -16, 18, -12};

static void scale_apply(void)
{
    scale_select(set.scale);
    scale_now.transpose = (int8_t)set.key;
}

/* a pitch -> PURE (the interval against the tonic) and CONCERT */
static int32_t finish_pitch(int32_t p)
{
    int32_t pc = (((p + 128) >> 8) - (SCALE_BASE + set.key) + 1200) % 12;
    if (set.pure && !scales[scale_now.scale].cents[pc]) p += pure_cents[pc] * 256 / 100;
    return p + set.concert * 256 / 100;
}
/* a step of the scale -> the pitch that sounds (CLOUD and MARKOV call this from the audio interrupt) */
static int32_t step_pitch(int32_t step) { return finish_pitch(scale_step_pitch(step)); }
static int32_t lowest_note(void) { return 53 + 12 * set.octave; }   /* F3 (the lowest key), by OCT- / OCT+ */

/* ---------------------------------------------------------------------------------------------- the sound
 * Every setting of a sound is one byte in pat.v[]: the pages and SAVE work on it by number. */
enum {
    PR_WILD = 0, PR_WALLS, PR_POINTS, PR_SWAY,
    PR_DICE, PR_TONE, PR_VOICES, PR_GLIDE,
    PR_ATK, PR_DEC, PR_SUS, PR_REL,
    PR_GRAINS, PR_DRIFT, PR_PAV, PR_CHAOS,
    PR_LFO_TGT, PR_LFO_RATE, PR_LFO_DEPTH, PR_LFO_SHAPE, PR_LFO_ON,
    PR_DENSITY, PR_SPREAD, PR_GRAVITY, PR_GRID, PR_ARP_ON, PR_ARP_LATCH,
    NPARAM
};
typedef struct { uint8_t lo, hi, step; } pdef_t;
static const pdef_t pdef[NPARAM] = {
    {0, 100, 1}, {0, 100, 1}, {3, NPT, 1}, {0, 100, 1},
    {0, DICES - 1, 1}, {0, 100, 2}, {1, NVOI, 1}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 2},
    {0, LFO_TARGETS - 1, 1}, {0, 100, 2}, {0, 100, 2}, {0, LFO_SHAPES - 1, 1}, {0, 1, 1},
    {0, 100, 2}, {0, 100, 2}, {0, 100, 2}, {0, 100, 5}, {0, 1, 1}, {0, 1, 1},
};

typedef struct { uint8_t v[NPARAM]; uint8_t pad[48 - NPARAM]; } patch_t;
static patch_t pat;

enum { VO_MONO = 1, VO_POLY = NVOI };          /* VOICES: 1 (MONO) .. 6 */
static const uint8_t defaults[NPARAM] = {
    30, 40, 8, 10,
    DI_GAUSS, 80, VO_POLY, 20,
    6, 40, 80, 36,
    0, 0, 26, 30,
    LT_WILD, 30, 30, LS_WALK, 0,
    40, 30, 50, 0, 0, 0,
};

#define FACTORY 8u
#define USERS 8u
static const char *const factory_names[FACTORY] = {
    "FIRST WALK", "BROWNIAN DRONE", "CAUCHY STORM", "GLASS SIEVE", "POLYTOPE", "PITHOPRAKTA", "SCREAM", "MONO WANDER"
};
/* a factory sound: the defaults, then these settings changed (number, value; 0xFF ends it) */
static const uint8_t factory_diff[FACTORY][48] = {
    {0xFF},
    {PR_WILD, 14, PR_WALLS, 70, PR_POINTS, 12, PR_SWAY, 22, PR_ATK, 60, PR_REL, 72, PR_PAV, 54, PR_DRIFT, 22, PR_TONE, 70,
     PR_LFO_ON, 1, PR_LFO_TGT, LT_WALLS, PR_LFO_DEPTH, 50, PR_LFO_RATE, 24, 0xFF},
    {PR_DICE, DI_CAUCHY, PR_WILD, 70, PR_WALLS, 80, PR_POINTS, 6, PR_SWAY, 46, PR_TONE, 70, PR_GRAINS, 40, PR_CHAOS, 60,
     PR_PAV, 30, 0xFF},
    {PR_DICE, DI_ARCSINE, PR_POINTS, 4, PR_WILD, 10, PR_WALLS, 20, PR_TONE, 96, PR_ATK, 0, PR_DEC, 58, PR_SUS, 28, PR_REL, 58,
     PR_DRIFT, 40, PR_PAV, 40, PR_CHAOS, 10, 0xFF},
    {PR_POINTS, 12, PR_WILD, 40, PR_WALLS, 50, PR_SWAY, 30, PR_GRAINS, 60, PR_PAV, 60, PR_CHAOS, 40, PR_ATK, 30, PR_REL, 60,
     PR_LFO_ON, 1, PR_LFO_TGT, LT_TONE, PR_LFO_DEPTH, 30, PR_LFO_RATE, 20, 0xFF},
    {PR_DICE, DI_UNIFORM, PR_WILD, 50, PR_WALLS, 60, PR_POINTS, 5, PR_SWAY, 0, PR_ATK, 0, PR_DEC, 44, PR_SUS, 34, PR_REL, 40,
     PR_GRAINS, 30, PR_PAV, 34, PR_DENSITY, 70, PR_SPREAD, 60, 0xFF},
    {PR_DICE, DI_LOGISTIC, PR_WILD, 90, PR_WALLS, 100, PR_SWAY, 70, PR_POINTS, 10, PR_TONE, 60, PR_DRIFT, 50, PR_CHAOS, 50,
     PR_PAV, 20, 0xFF},
    {PR_VOICES, VO_MONO, PR_GLIDE, 34, PR_WILD, 24, PR_WALLS, 36, PR_SWAY, 50, PR_DRIFT, 30, PR_PAV, 30, PR_LFO_ON, 1,
     PR_LFO_TGT, LT_TONE, PR_LFO_DEPTH, 40, PR_LFO_RATE, 30, PR_TONE, 64, 0xFF},
};

static struct { uint32_t magic; patch_t user[USERS]; } store;
#define PRESET_MAGIC 0x31414C41u                /* "ALA1" */
#define PRESET_BLOB 0u
static uint8_t preset, last_user = FACTORY;

static void preset_name(uint8_t p, char *b)
{
    if (p < FACTORY) { put_str(b, factory_names[p]); return; }
    put_str(b, "USER ");
    b[5] = (char)('1' + p - FACTORY);
    b[6] = 0;
}

static int patch_ok(const patch_t *s)           /* a sound read from flash, checked value by value */
{
    for (uint32_t i = 0; i < NPARAM; i++) if (s->v[i] < pdef[i].lo || s->v[i] > pdef[i].hi) return 0;
    return 1;
}

static void factory_patch(uint8_t i, patch_t *p)
{
    for (uint32_t k = 0; k < sizeof p->pad; k++) p->pad[k] = 0;
    for (uint32_t k = 0; k < NPARAM; k++) p->v[k] = defaults[k];
    const uint8_t *d = factory_diff[i % FACTORY];
    for (uint32_t k = 0; k + 1u < sizeof factory_diff[0] && d[k] != 0xFF; k += 2)
        if (d[k] < NPARAM) p->v[d[k]] = d[k + 1];
}

static void preset_load(uint8_t p)
{
    if (p >= FACTORY + USERS) p = 0;
    preset = p;
    patch_t next;
    if (p < FACTORY) factory_patch(p, &next);
    else { next = store.user[p - FACTORY]; if (!patch_ok(&next)) factory_patch(p % FACTORY, &next); }
    /* (the ARP's on / off and LATCH stay as you left them: a sound is a sound) */
    next.v[PR_ARP_ON] = pat.v[PR_ARP_ON];
    next.v[PR_ARP_LATCH] = pat.v[PR_ARP_LATCH];
    pat = next;
    if (p >= FACTORY) last_user = p;
}

static void presets_init(void)
{
    if (blob_load(PRESET_BLOB, &store, sizeof store) < 0 || store.magic != PRESET_MAGIC) {
        store.magic = PRESET_MAGIC;
        for (uint32_t i = 0; i < USERS; i++) factory_patch((uint8_t)i, &store.user[i]);
    }
    for (uint32_t i = 0; i < USERS; i++) if (!patch_ok(&store.user[i])) factory_patch((uint8_t)i, &store.user[i]);
}

static void held_publish(void);
static void midi_program(uint32_t p) { preset_load((uint8_t)(p % (FACTORY + USERS))); }

static void glo_key(uint8_t note)               /* a key on the GLO page: the new KEY; everything moves with it */
{
    set.key = (uint8_t)(note % 12u);
    scale_apply();
    held_publish();
}

/* ------------------------------------------------------------------------------------- the derived settings */
static uint32_t blocks_of(uint32_t ms) { uint32_t b = ms * 2756u / 1000u; return b ? b : 1u; }
static uint32_t lfo_mhz(void)                   /* 0.02 .. 10 Hz, in thousandths */
{
    uint32_t e = pat.v[PR_LFO_RATE] * 9u * 768u / 100u, oct = e / 768u;
    return ((20u * (exp2_q30[e % 768u] >> 14)) >> 16) << oct;
}
static uint32_t bpm_now(void) { uint32_t b = (clock_bpm10() + 5u) / 10u; return b < 30u ? 30u : b > 300u ? 300u : b; }
static int32_t tone_of(uint8_t v) { return (52 + v * 66 / 100) * 256; }   /* TONE: 147 Hz .. 12.5 kHz (a pitch, Q8) */
static int32_t wild_of(uint8_t v) { return v * v * 2 + v * 20; }         /* (slow at first: the fine end is the musical one) */

static void sound_publish(void)
{
    wild_q15 = wild_of(pat.v[PR_WILD]);
    walls_q15 = pat.v[PR_WALLS] * 480;          /* (up to 1.5: at 100 a point may go anywhere) */
    npoints = pat.v[PR_POINTS];
    sway_q15 = pat.v[PR_SWAY] * 327;
    dice = pat.v[PR_DICE];
    tone_q8 = tone_of(pat.v[PR_TONE]);
    nvoices = pat.v[PR_VOICES];
    mono = nvoices <= 1u;
    glide_k = pat.v[PR_GLIDE] ? (int32_t)(300000u / blocks_of(time_ms[pat.v[PR_GLIDE] * 60u / 100u])) : 65536;
    if (glide_k > 65536) glide_k = 65536;
    voice_lvl = mono ? 12500 : 12500;
    atk_step = (int32_t)(32767u / blocks_of(time_ms[pat.v[PR_ATK] * 70u / 100u]));
    if (!atk_step) atk_step = 1;
    dec_fall = (int32_t)(fall_q24[pat.v[PR_DEC] * 85u / 100u] >> 9);
    sus_q15 = pat.v[PR_SUS] * 327;
    rel_fall = (int32_t)(fall_q24[pat.v[PR_REL] * 85u / 100u] >> 9);
    gr_amt_q15 = pat.v[PR_GRAINS] * 327;
    dr_amt_q15 = pat.v[PR_DRIFT] * 327;
    pav_amt_q15 = pat.v[PR_PAV] * 327;
    chaos_q15 = pat.v[PR_CHAOS] * 327;
    lfo_inc = lfo_mhz() * 97392u / 1000u;
    lfo_on_now = pat.v[PR_LFO_ON];
    lfo_depth_q15 = pat.v[PR_LFO_DEPTH] * 327;
    lfo_target = pat.v[PR_LFO_TGT];
    lfo_shape = pat.v[PR_LFO_SHAPE];
    level_q15 = 22000;
    arp_on = pat.v[PR_ARP_ON];
    cl_density = pat.v[PR_DENSITY];
    cl_spread = pat.v[PR_SPREAD];
    cl_gravity = pat.v[PR_GRAVITY];
    cl_grid = pat.v[PR_GRID];
    fx_bpm = bpm_now();
}

/* ---------------------------------------------------------------------------------------------- playing
 * The keys and MIDI go to the voices (ARP off) or into the held list the CLOUD throws round (ARP on). */
static uint8_t held_note[HELD_MAX], held_n;
static uint8_t rec_on, cur_trk;

static int32_t note_step(int32_t note) { return scale_note_step(note); }   /* a key -> the nearest step of the scale */
static int32_t note_pitch(int32_t note) { return step_pitch(note_step(note)); }

static void held_publish(void)
{
    held_pub.n = 0;
    for (uint8_t i = 0; i < held_n; i++) held_pub.step[i] = (int16_t)note_step(held_note[i]);
    held_pub.n = held_n;
    held_seq++;
}
static void held_add(uint8_t note)
{
    for (uint8_t i = 0; i < held_n; i++) if (held_note[i] == note) return;
    if (held_n < HELD_MAX) held_note[held_n++] = note;
    held_publish();
}
static void held_remove(uint8_t note)
{
    for (uint8_t i = 0; i < held_n; i++)
        if (held_note[i] == note) { for (uint8_t j = i; j + 1u < held_n; j++) held_note[j] = held_note[j + 1u]; held_n--; break; }
    held_publish();
}

static uint8_t down_map[128 / 8];
static uint32_t down_count(void)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < sizeof down_map; i++) for (uint8_t b = down_map[i]; b; b &= (uint8_t)(b - 1u)) n++;
    return n;
}
static void arp_take(uint8_t on, uint8_t note)
{
    uint8_t was_down = (down_map[note / 8u] >> (note % 8u)) & 1u;
    if (on && pat.v[PR_ARP_LATCH] && !down_count()) { held_n = 0; held_publish(); }
    if (on) down_map[note / 8u] |= (uint8_t)(1u << (note % 8u));
    else down_map[note / 8u] &= (uint8_t)~(1u << (note % 8u));
    if (on) held_add(note);
    else if (was_down && !pat.v[PR_ARP_LATCH]) held_remove(note);
}
static void arp_unlatch(void)
{
    uint8_t keep[HELD_MAX], n = 0;
    for (uint8_t i = 0; i < held_n; i++) if ((down_map[held_note[i] / 8u] >> (held_note[i] % 8u)) & 1u) keep[n++] = held_note[i];
    for (uint8_t i = 0; i < n; i++) held_note[i] = keep[i];
    held_n = n;
    held_publish();
}

static void play(uint8_t on, uint8_t note)      /* a key or MIDI, through the CLOUD when it is on */
{
    uint32_t ch_out = midi_out_ch();
    if (on) midi_send(0x90u | ch_out, note, 100u);
    else midi_send(0x80u | ch_out, note, 0);
    if (pat.v[PR_ARP_ON]) { arp_take(on, note); return; }   /* (with the CLOUD on, what it throws is recorded) */
    note_send(on, note, note_pitch(note), 0);
    if (on && rec_on) rec_note(note_step(note));
}

static void all_off(void)
{
    held_n = 0;
    for (uint32_t i = 0; i < sizeof down_map; i++) down_map[i] = 0;
    held_publish();
    note_send(2, 0, 0, 0);
}

static const char *message;
static uint32_t message_at;
static void say(const char *text) { message = text; message_at = fm1_ms; }

static void hold_set(uint8_t on)
{
    hold_on = on;
    say(on ? "HOLD: THE NOTES GO ON" : "HOLD OFF: THE NOTES END");
}

/* ---------------------------------------------------------------------------------------------------- MARKOV */
static void track_clear(uint32_t t)
{
    trk[t].n = 0;
    for (uint32_t i = 0; i < TRK_MAX; i++) { trk[t].tok[i] = 0; trk[t].played[i] = 0; }
}
static void rec_set(uint8_t on)                 /* REC: with PLAY stopped, the track starts afresh, a note a step;
                                                 * with PLAY running, overdub: it goes on looping, the notes played are
                                                 * added, SEL held erases */
{
    rec_on = on;
    rec_track = cur_trk;
    if (on && !clk_run) { track_clear(cur_trk); trk[cur_trk].len = 1; }
}

/* ---------------------------------------------------------------------------------------------- MIDI in */
static uint8_t midi_held[128 / 8];
static void live_note(uint32_t on, uint32_t note, uint32_t vel)
{
    (void)vel;
    note &= 127u;
    if (on) midi_held[note / 8u] |= (uint8_t)(1u << (note % 8u));
    else midi_held[note / 8u] &= (uint8_t)~(1u << (note % 8u));
    if (pat.v[PR_ARP_ON]) { arp_take((uint8_t)on, (uint8_t)note); return; }
    note_send((uint8_t)on, (uint8_t)note, note_pitch((int32_t)note), 0);
    if (on && rec_on) rec_note(note_step((int32_t)note));
}
static void live_panic(void)
{
    for (uint32_t i = 0; i < sizeof midi_held; i++) midi_held[i] = 0;
    all_off();
}
static void midi_cc(uint32_t n, uint32_t v)
{
    if (n == 1u) { pat.v[PR_LFO_DEPTH] = (uint8_t)(v * 100u / 127u); if (v) pat.v[PR_LFO_ON] = 1; }   /* the mod wheel */
    if (n == 20u) pat.v[PR_WILD] = (uint8_t)(v * 100u / 127u);
    if (n == 21u) pat.v[PR_WALLS] = (uint8_t)(v * 100u / 127u);
    if (n == 22u) pat.v[PR_POINTS] = (uint8_t)(3u + v * (NPT - 3u) / 127u);
    if (n == 23u) pat.v[PR_SWAY] = (uint8_t)(v * 100u / 127u);
    if (n == 64u && (v >= 64u) != hold_on) hold_set(v >= 64u);                    /* the sustain pedal: HOLD */
    if (n == 80u) storm_on = v >= 64u;                                            /* CC 80: STORM */
}

/* -------------------------------------------------------------------------------------------- the screen
 * As LOOPHEADS, BUOY, SWELL, SINEFX, LARSEN, SKIRL, ROSIN, CEPHEID: IBM Plex Mono, the title and the battery on top, the
 * SOUND LINE under it on every page, a picture, the four knobs numbered underneath, a hint at the bottom. ALEA's colours:
 * terracotta for the wave and the dice, sand for the cloud and the grains, sky, lime and rose for the three tracks,
 * coral for DRIFT, lilac for PAVILION. */
#include "ui_font.h"
#include "alea_boot_logo.h"

#define C_BG RGB(18, 18, 23)
#define C_INK RGB(238, 230, 212)
#define C_INK_DIM RGB(120, 116, 110)
#define C_DICE RGB(240, 156, 68)
#define C_DICE_DIM RGB(104, 70, 40)
#define C_SAND RGB(226, 200, 150)
#define C_SKY RGB(126, 196, 240)
#define C_LIME RGB(176, 222, 120)
#define C_ROSE RGB(240, 140, 190)
#define C_CORAL RGB(255, 128, 104)
#define C_LILAC RGB(196, 150, 255)
#define C_RED RGB(255, 84, 68)
#define C_OFF RGB(136, 138, 150)
#define C_RULE RGB(44, 44, 56)
#define C_GRAPH RGB(30, 30, 40)
#define UI_LEFT 15u
#define UI_WIDTH 210u
#define UI_FOOTER_Y 218u
#define UI_BATTERY_WIDTH 27u
#define LINE_Y 46u
#define PIC_Y 66u
#define PIC_H 64u
#define ROW_Y 136u
#define ROW_H 19u
#define BOOT_LOGO_MS 1800u

static const uint16_t trk_colour[NTRK] = {C_SKY, C_LIME, C_ROSE};
enum { P_HOME, P_FX, P_EDIT, P_ENV, P_LFO, P_ARP, P_SEQ, P_GLO };
static uint8_t glo_page2;

static void ui_text(uint32_t x, uint32_t y, uint32_t width, const felucca_font_t *font, const char *text, uint16_t color, int align)
{
    draw_text_box_bg(x, y, width, font, text, color, align, C_BG);
}
static void ui_divider(uint32_t y, uint16_t color) { lcd_fill(UI_LEFT, y, UI_WIDTH, 1, color); }
static void ui_footer(const char *hint, uint16_t color) { ui_text(UI_LEFT, UI_FOOTER_Y, UI_WIDTH, &UI_SMALL, hint, color, 1); }

static void ui_row(uint32_t knob, const char *label, const char *value, uint16_t value_colour)
{
    char n[3] = {(char)('1' + knob), ' ', 0};
    cv_begin(UI_WIDTH, UI_BODY.h, C_BG);
    if (*label || *value) {
        int32_t x = cv_text(0, 0, &UI_BODY, n, C_OFF, C_BG);
        if (*label) x = cv_text(x, 0, &UI_BODY, label, C_INK, C_BG);
        int32_t w = text_w(&UI_BODY, value);
        if (w <= (int32_t)UI_WIDTH - x) cv_text((int32_t)UI_WIDTH - w, 0, &UI_BODY, value, value_colour, C_BG);
        else cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, value), ((int32_t)UI_BODY.h - (int32_t)UI_SMALL.h) / 2, &UI_SMALL, value, value_colour, C_BG);
    }
    cv_blit(UI_LEFT, ROW_Y + knob * ROW_H);
}

#if !BOARD_SMK37
static uint8_t read_battery_level(uint32_t now)
{
    static uint32_t last_read;
    static int32_t average;
    static uint8_t level = UINT8_MAX;
    if (now - last_read >= 250u) {
        last_read = now;
        int32_t raw = fm1_adc_read(FM1_ADC_BATT);
        if (raw > 0) {
            average = average ? average + (raw * 16 - average) / 4 : raw * 16;
            level = average >= 591 * 16 ? 3 : average >= 561 * 16 ? 2 : average >= 531 * 16 ? 1 : 0;
        }
    }
    return level;
}

static void draw_battery(uint8_t level)
{
    uint16_t outline = level == UINT8_MAX ? C_RULE : C_OFF;
    cv_begin(UI_BATTERY_WIDTH, 12, C_BG);
    cv_rect(0, 0, 24, 12, outline);
    cv_rect(1, 1, 22, 10, C_BG);
    cv_rect(24, 4, 3, 4, outline);
    if (level != UINT8_MAX)
        for (uint32_t i = 0; i < level; i++) cv_rect(3 + i * 6, 3, 5, 6, C_DICE);
    cv_blit(UI_LEFT + UI_WIDTH - UI_BATTERY_WIDTH, 17);
}
#endif

static void draw_boot_logo(void)
{
    lcd_fill(0, 0, 240, 240, C_BG);
    uint32_t run = 0, remaining = 0;
    uint16_t color = 0;
    for (uint32_t y = 0; y < BOOT_LOGO_HEIGHT; y += cv_h) {
        cv_begin(BOOT_LOGO_WIDTH, BOOT_LOGO_HEIGHT - y, C_BG);
        uint16_t *pixel = cv_px;
        uint32_t pixels = cv_w * cv_h;
        while (pixels) {
            if (!remaining) {
                remaining = boot_logo_runs[run++];
                color = swap16(boot_logo_runs[run++]);
            }
            uint32_t count = remaining < pixels ? remaining : pixels;
            remaining -= count;
            pixels -= count;
            while (count--) *pixel++ = color;
        }
        cv_blit(BOOT_LOGO_X, BOOT_LOGO_Y + y);
    }
    ui_text(UI_LEFT, 214, UI_WIDTH, &UI_SMALL, "v" APP_VER, C_OFF, 1);
}

static void fmt(char *b, int32_t v, const char *unit) { put_str(put_num(b, v, 0), unit); }
static void fmt_ms(char *b, uint32_t ms)
{
    if (ms < 1000u) { fmt(b, (int32_t)ms, " MS"); return; }
    char *p = put_num(b, (int32_t)(ms / 1000u), 0);
    if (ms < 10000u && ms % 1000u) { *p++ = '.'; *p++ = (char)('0' + ms % 1000u / 100u); }
    put_str(p, " S");
}
static void fmt_hz(char *b, uint32_t mhz)
{
    char *p;
    if (mhz < 1000u) { p = put_str(b, "0."); *p++ = (char)('0' + mhz / 100u); *p++ = (char)('0' + mhz / 10u % 10u); put_str(p, " HZ"); return; }
    if (mhz >= 1000000u) { p = put_num(b, (int32_t)(mhz / 1000000u), 0); *p++ = '.'; *p++ = (char)('0' + mhz % 1000000u / 100000u); put_str(p, " KHZ"); return; }
    p = put_num(b, (int32_t)(mhz / 1000u), 0);
    if (mhz < 100000u) { *p++ = '.'; *p++ = (char)('0' + mhz % 1000u / 100u); }
    put_str(p, " HZ");
}
static char *put_note(char *b, int32_t pitch)   /* "A3" (the nearest note, CONCERT taken out) */
{
    int32_t n = (pitch - set.concert * 256 / 100 + 128) >> 8;
    if (n < 0) n = 0;
    char *p = put_str(b, pc_names[n % 12]);
    return put_num(p, n / 12 - 1, 0);
}

static void cv_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    for (int32_t dy = -r; dy <= r; dy++)
        for (int32_t dx = -r; dx <= r; dx++)
            if (dx * dx + dy * dy <= r * r + r / 2) cv_pset(cx + dx, cy + dy, c);
}
static uint16_t blend(uint16_t a, uint16_t b, int32_t t)   /* RGB565: a .. b, t 0 .. 256 */
{
    t = clampi(t, 0, 256);
    int32_t ra = a >> 11, ga = (a >> 5) & 63, ba = a & 31, rb = b >> 11, gb = (b >> 5) & 63, bb = b & 31;
    return (uint16_t)(((ra + (rb - ra) * t / 256) << 11) | ((ga + (gb - ga) * t / 256) << 5) | (ba + (bb - ba) * t / 256));
}

/* --- values as words */
static uint32_t cloud_rate10(uint8_t d) { return 441000u / (uint32_t)(88200 * 64 / (64 + d * d / 4)); }   /* notes a second, x10 */
static void fmt_param(char *b, uint8_t id)
{
    uint8_t v = pat.v[id];
    char *p;
    switch (id) {
    case PR_WILD: if (!v) put_str(b, "STILL"); else fmt(b, v, "%"); return;
    case PR_SWAY: if (!v) put_str(b, "EVEN"); else fmt(b, v, "%"); return;
    case PR_POINTS: fmt(b, v, " POINTS"); return;
    case PR_DICE: put_str(b, dice_names[v % DICES]); return;
    case PR_TONE: if (v >= 100u) put_str(b, "OPEN"); else fmt_hz(b, pitch_hz_q8(tone_of(v)) * 1000u / 256u); return;
    case PR_VOICES: if (v <= 1u) put_str(b, "MONO"); else fmt(b, v, " VOICES"); return;
    case PR_GLIDE: if (!v) put_str(b, "OFF"); else fmt_ms(b, time_ms[v * 60u / 100u]); return;
    case PR_ATK: fmt_ms(b, time_ms[v * 70u / 100u]); return;
    case PR_DEC: case PR_REL: fmt_ms(b, time_ms[v * 85u / 100u]); return;
    case PR_GRAINS: case PR_DRIFT: case PR_PAV: if (!v) put_str(b, "OFF"); else fmt(b, v, "%"); return;
    case PR_CHAOS: if (!v) put_str(b, "TAME"); else fmt(b, v, "%"); return;
    case PR_LFO_TGT: put_str(b, lfo_target_names[v % LFO_TARGETS]); return;
    case PR_LFO_RATE: fmt_hz(b, lfo_mhz()); return;
    case PR_LFO_SHAPE: put_str(b, lfo_shape_names[v % LFO_SHAPES]); return;
    case PR_DENSITY: {
        uint32_t r = cloud_rate10(v);
        p = put_num(b, (int32_t)(r / 10u), 0);
        if (r < 100u) { *p++ = '.'; *p++ = (char)('0' + r % 10u); }
        put_str(p, " A SEC");
        return;
    }
    case PR_GRAVITY:
        if (v == 50u) put_str(b, "CENTRE");
        else put_str(put_num(put_str(b, v > 50u ? "UP " : "DOWN "), v > 50u ? (v - 50) * 2 : (50 - v) * 2, 0), "%");
        return;
    case PR_GRID: if (!v) put_str(b, "FREE"); else if (v >= 100u) put_str(b, "ON THE 16THS"); else fmt(b, v, "%"); return;
    default: fmt(b, v, "%"); return;
    }
}
static const char *param_label(uint8_t id)
{
    static const char *const labels[NPARAM] = {
        "WILD", "WALLS", "POINTS", "SWAY",
        "DICE", "TONE", "VOICES", "GLIDE",
        "ATTACK", "DECAY", "SUSTAIN", "RELEASE",
        "GRAINS", "DRIFT", "PAVILION", "CHAOS",
        "TARGET", "RATE", "DEPTH", "SHAPE", "LFO",
        "DENSITY", "SPREAD", "GRAVITY", "GRID", "ARP", "LATCH",
    };
    return id < NPARAM ? labels[id] : "";
}

/* --- the SOUND LINE, on every page: the sound's name, HOLD or STORM, the voices sounding, the output level */
static void draw_sound_line(void)
{
    char b[32];
    cv_begin(UI_WIDTH, 16, C_BG);
    uint32_t nv = pat.v[PR_VOICES] < 1u ? 1u : pat.v[PR_VOICES] > NVOI ? NVOI : pat.v[PR_VOICES];
    int32_t dots = (int32_t)UI_WIDTH - 52 - (int32_t)nv * 7;   /* (a dot a voice in use, lit while it sounds) */
    for (uint32_t i = 0; i < nv; i++) cv_disc(dots + 3 + (int32_t)i * 7, 8, 2, voice_pub[i] >= 0 ? C_DICE : C_RULE);
    /* the sound's name, and HOLD or STORM after it; when both do not fit before the dots, the tag takes the name's place */
    const char *tag = storm_pub > 4000 ? "STORM" : hold_on ? "HOLD" : 0;
    uint16_t tc = storm_pub > 4000 ? C_RED : C_DICE;
    preset_name(preset, b);
    int32_t room = dots - 6;
    if (tag && text_w(&UI_SMALL, b) + 8 + text_w(&UI_SMALL, tag) > room) cv_text(0, 1, &UI_SMALL, tag, tc, C_BG);
    else {
        int32_t x = cv_text(0, 1, &UI_SMALL, b, C_INK, C_BG);
        if (tag) cv_text(x + 8, 1, &UI_SMALL, tag, tc, C_BG);
    }
    int32_t w = 44, x0 = (int32_t)UI_WIDTH - w, lv = clampi(out_lev_pub * w / 20000, 0, w);
    cv_rect(x0, 6, w, 5, C_GRAPH);
    cv_rect(x0, 6, lv, 5, lim_pub < 30000 ? C_RED : C_DICE_DIM);
    cv_rect(x0 + 12000 * w / 20000, 3, 1, 11, C_OFF);
    cv_blit(UI_LEFT, LINE_Y);
}

/* --- HOME: the wave as it is now, its points and their walls; the note and the dice */
static void draw_home_pic(void)
{
    cv_begin(224, PIC_H, C_BG);
    char b[24];
    int32_t x0 = 2, W = 148, mid = 31, A = 25;
    uint32_t n = wave_n_pub, live = note_pub >= 0 && n >= 3u;
    if (!live) n = pat.v[PR_POINTS];
    if (n > NPT) n = NPT;
    if (n < 3u) n = 3;
    int32_t wall = clampi(pat.v[PR_WALLS] * 480 * A / 32768, 0, A + 6);
    int32_t px[NPT + 1], py[NPT + 1];
    for (uint32_t i = 0; i < n; i++) {
        uint32_t at = live ? wave_x_pub[i] : i * 256u / n;
        int32_t home = sinq(at << 24) * 26000 / 32768;
        int32_t y = live ? wave_y_pub[i] : home;
        px[i] = x0 + (int32_t)at * W / 256;
        py[i] = mid - y * A / 32768;
        int32_t hy = mid - home * A / 32768;   /* (the walls round the point's home) */
        cv_rect(px[i], clampi(hy - wall, 0, PIC_H - 1), 1, clampi(2 * wall + 1, 1, PIC_H), C_GRAPH);
        cv_rect(px[i] - 2, clampi(hy - wall, 0, PIC_H - 1), 5, 1, C_RULE);
        cv_rect(px[i] - 2, clampi(hy + wall, 0, PIC_H - 1), 5, 1, C_RULE);
    }
    px[n] = x0 + W;
    py[n] = py[0];
    cv_rect(x0, mid, W, 1, C_RULE);
    uint16_t c = live ? C_DICE : C_DICE_DIM;
    uint8_t steps = pat.v[PR_WILD] && (pat.v[PR_DICE] == DI_ARCSINE || pat.v[PR_DICE] == DI_LOGISTIC);   /* (flat steps) */
    for (uint32_t i = 0; i < n; i++) {
        int32_t y0 = clampi(py[i], 0, PIC_H - 1), y1 = clampi(py[i + 1], 0, PIC_H - 1);
        if (steps) { cv_line(px[i], y0, px[i + 1], y0, c); cv_line(px[i + 1], y0, px[i + 1], y1, c); }
        else cv_line(px[i], y0, px[i + 1], y1, c);
    }
    for (uint32_t i = 0; i < n; i++) cv_disc(px[i], clampi(py[i], 1, PIC_H - 2), 1, live ? C_INK : C_INK_DIM);
    /* the note, big; the dice under it */
    int32_t tx = x0 + W + 8;
    if (note_pub >= 0) { put_note(b, note_pub); cv_text(tx, 8, &UI_LARGE, b, C_INK, C_BG); }
    else { cv_text(tx, 12, &UI_SMALL, "PLAY", C_INK_DIM, C_BG); cv_text(tx, 26, &UI_SMALL, "A NOTE", C_INK_DIM, C_BG); }
    cv_text(tx, 44, &UI_SMALL, dice_names[pat.v[PR_DICE] % DICES], C_DICE, C_BG);
    cv_blit(8, PIC_Y);
}

static void param_row(uint32_t knob, uint8_t id, uint16_t colour)
{
    char v[24];
    fmt_param(v, id);
    ui_row(knob, param_label(id), v, colour);
}

/* --- EDIT: the DICE's distribution (how often each size of step comes up), the TONE's cutoff beside it */
static void draw_edit_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = 150, base = PIC_H - 6, H = PIC_H - 18;
    uint32_t hist[50] = {0}, top = 1;
    const int16_t *d = &dist_q15[(pat.v[PR_DICE] % DICES) * 256u];
    for (uint32_t i = 0; i < 256u; i++) { uint32_t k = (uint32_t)(d[i] + 32768) * 50u >> 16; if (k > 49u) k = 49u; hist[k]++; }
    for (uint32_t k = 0; k < 50u; k++) if (hist[k] > top) top = hist[k];
    cv_rect(0, base, W, 1, C_RULE);
    cv_rect(W / 2, base - H, 1, H, C_GRAPH);
    for (uint32_t k = 0; k < 50u; k++) {
        int32_t h = (int32_t)(hist[k] * (uint32_t)H / top);
        if (hist[k] && h < 1) h = 1;
        cv_rect((int32_t)k * 3, base - h, 2, h, C_DICE);
    }
    cv_text(0, 0, &UI_SMALL, dice_names[pat.v[PR_DICE] % DICES], C_DICE, C_BG);
    /* TONE: a little low-pass curve */
    int32_t tx = W + 12, tw = (int32_t)UI_WIDTH - tx, cut = tx + pat.v[PR_TONE] * (tw - 8) / 100;
    cv_line(tx, 24, cut, 24, C_SKY);
    cv_line(cut, 24, clampi(cut + 10, 0, (int32_t)UI_WIDTH - 1), base, C_SKY);
    cv_text(tx, 0, &UI_SMALL, "TONE", C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- ENV: the envelope's shape */
static void draw_env_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH, base = PIC_H - 4, top = 10, H = base - top;
    int32_t xa = 2 + pat.v[PR_ATK] * 50 / 100, xd = xa + 4 + pat.v[PR_DEC] * 50 / 100, xr = W - 6 - pat.v[PR_REL] * 60 / 100;
    if (xr < xd + 12) xr = xd + 12;
    int32_t sy = base - pat.v[PR_SUS] * H / 100;
    cv_rect(0, base, W, 1, C_RULE);
    cv_line(0, base, xa, top, C_DICE);
    cv_line(xa, top, xd, sy, C_DICE);
    cv_line(xd, sy, xr, sy, C_DICE);
    cv_line(xr, sy, W - 1, base, C_DICE);
    cv_rect(xr, top, 1, base - top, C_RULE);
    cv_text(0, 0, &UI_SMALL, "EVERY VOICE", C_OFF, C_BG);
    const char *t = "LET GO";
    cv_text(xr - text_w(&UI_SMALL, t) - 3, 0, &UI_SMALL, t, C_OFF, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- FX: three panels. GRAINS: each grain a dot (how far back, how high, how loud); DRIFT: an echo's repeats, bending
 * as its time wanders; PAVILION: the Philips Pavilion's ruled shells, lit as the hall rings */
static void draw_fx_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t pw = 66, top = 14, H = PIC_H - top - 2;
    /* GRAINS */
    uint8_t on = pat.v[PR_GRAINS] != 0;
    cv_text(0, 0, &UI_SMALL, "GRAINS", on ? C_SAND : C_INK_DIM, C_BG);
    cv_rect(0, top, pw, H, C_GRAPH);
    for (uint32_t k = 0; k < NGR; k++) {
        if (!gr_amp_pub[k]) continue;
        int32_t x = pw - 3 - gr_back_pub[k] * (pw - 6) / 255, y = top + H - 3 - gr_pitch_pub[k] * (H - 6) / 255;
        cv_disc(x, y, 1 + gr_amp_pub[k] / 64, blend(C_GRAPH, C_SAND, 90 + gr_amp_pub[k] * 2 / 3));
    }
    /* DRIFT */
    int32_t dx0 = pw + 6;
    on = pat.v[PR_DRIFT] != 0;
    cv_text(dx0, 0, &UI_SMALL, "DRIFT", on ? C_CORAL : C_INK_DIM, C_BG);
    {
        int32_t base = top + H - 1, h = 6 + pat.v[PR_DRIFT] * 22 / 100, x = dx0 + 2, step = 12;
        int32_t fb = 8000 + pat.v[PR_DRIFT] * 150, wob = dr_off_pub * (2 + pat.v[PR_CHAOS] / 12) / 32768;
        cv_rect(dx0, base, pw, 1, C_RULE);
        cv_rect(x, base - 26, 3, 26, C_DICE);
        for (uint32_t k = 1; k < 6u && on; k++) {
            int32_t xx = x + (int32_t)k * step + wob * (int32_t)k / 2;
            if (xx < dx0 || xx > dx0 + pw - 3) break;
            cv_rect(xx, base - h, 3, h, C_CORAL);
            h = h * fb >> 15;
            if (h < 1) break;
        }
    }
    /* PAVILION: two edges and the straight lines between them, twisting (a hyperbolic paraboloid) */
    int32_t px0 = 2 * pw + 12;
    on = pat.v[PR_PAV] != 0;
    cv_text(px0, 0, &UI_SMALL, "PAVILION", on ? C_LILAC : C_INK_DIM, C_BG);
    {
        int32_t lit = on ? 110 + clampi(pav_lev_pub * 146 / 5000, 0, 146) : 40;
        uint16_t c = blend(C_GRAPH, C_LILAC, lit);
        int32_t w = (int32_t)UI_WIDTH - px0 - 2;
        for (int32_t k = 0; k <= 8; k++) {
            int32_t ax = px0 + k * w / 16, ay = top + H - 2 - k * (H - 8) / 8;   /* (one edge: rising to the right) */
            int32_t bx = px0 + w / 2 + k * w / 16, by = top + H - 2;              /* (the other: along the ground) */
            cv_line(ax, ay, bx, by, c);
        }
    }
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- LFO: its shape, a dot where it is (WALK: where it has wandered) */
static int32_t lfo_shape_at(uint32_t ph, uint8_t shp)
{
    switch (shp) {
    case LS_TRIANGLE: { int32_t t = (int32_t)(ph >> 16); return t < 32768 ? t * 2 - 32767 : (65535 - t) * 2 - 32767; }
    case LS_SQUARE: return ph < 0x80000000u ? 32767 : -32767;
    case LS_RANDOM: { uint32_t s = (ph >> 29) * 2654435761u; return (int32_t)(s >> 16) - 32768; }
    case LS_WALK: {                             /* (a fixed walk to show the shape) */
        int32_t v = 0, w = 0;
        uint32_t r = 0x2545F491u, steps = ph >> 25;
        for (uint32_t i = 0; i <= steps; i++) { v = clampi(v + (int32_t)(rnd_next(&r) >> 4) - 2048, -2400, 2400); w = clampi(w + v, -30000, 30000); }
        return w;
    }
    default: return sinq(ph);
    }
}
static void draw_lfo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    uint8_t shp = pat.v[PR_LFO_SHAPE];
    int32_t mid = PIC_H / 2, depth = pat.v[PR_LFO_ON] ? pat.v[PR_LFO_DEPTH] : 0, prev = mid, amp = depth ? 4 + depth * 24 / 100 : 14;
    uint16_t c = depth ? C_INK : C_INK_DIM;
    for (uint32_t x = 0; x < UI_WIDTH; x++) {
        int32_t y = mid - lfo_shape_at(x * (0xFFFFFFFFu / UI_WIDTH), shp) * amp / 32768;
        if (x) cv_line((int32_t)x - 1, prev, (int32_t)x, y, c);
        prev = y;
    }
    uint32_t ph = lfo_ph_pub;
    int32_t x = (int32_t)((ph >> 16) * UI_WIDTH >> 16);
    int32_t y = mid - (shp == LS_WALK ? lfo_now_pub : lfo_shape_at(ph, shp)) * amp / 32768;
    cv_disc(x, clampi(y, 3, PIC_H - 4), 3, C_DICE);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_chance(int32_t W)              /* CHANCE (ALGORITHM), top right, when it is under 100 */
{
    if (chance_pct >= 100u) return;
    char b[16];
    put_str(put_num(put_str(b, "CHANCE "), (int32_t)chance_pct, 0), "%");
    int32_t w = text_w(&UI_SMALL, b);
    cv_rect(W - w - 2, 0, w + 2, UI_SMALL.h, C_BG);
    cv_text(W - w, 0, &UI_SMALL, b, C_DICE, C_BG);
}

/* --- ARP: the CLOUD, its last notes as dots drifting left as they age (the newest on the right), the held keys as
 * lines across */
static void draw_arp_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH;
    if (!pat.v[PR_ARP_ON]) cv_text(0, 20, &UI_SMALL, "ARP: START (THEN HOLD KEYS)", C_DICE, C_BG);
    else if (!held_n) cv_text(0, 20, &UI_SMALL, "HOLD SOME KEYS", C_OFF, C_BG);
    else {
        int32_t lo = 999, hi = -999;
        for (uint32_t i = 0; i < held_pub.n; i++) { if (held_pub.step[i] < lo) lo = held_pub.step[i]; if (held_pub.step[i] > hi) hi = held_pub.step[i]; }
        int32_t pad = 3 + pat.v[PR_SPREAD] * 12 / 100;
        lo -= pad; hi += pad;
        int32_t g = (pat.v[PR_GRAVITY] - 50) * 8 / 50;
        lo += g; hi += g;
        if (hi - lo < 6) hi = lo + 6;
        for (uint32_t i = 0; i < held_pub.n; i++) {
            int32_t y = PIC_H - 3 - (held_pub.step[i] - lo) * (PIC_H - 6) / (hi - lo);
            for (int32_t x = 0; x < W; x += 4) cv_rect(x, y, 2, 1, C_RULE);
        }
        uint32_t now = cl_clock, span = 4u * 44100u;
        for (uint32_t k = 0; k < CL_HIST; k++) {
            uint32_t age = now - cl_hist_t[k];
            if (age >= span || !cl_hist_t[k]) continue;
            int32_t x = W - 4 - (int32_t)(age * (uint32_t)(W - 8) / span);
            int32_t y = PIC_H - 3 - (cl_hist_step[k] - lo) * (PIC_H - 6) / (hi - lo);
            int32_t fade = 256 - (int32_t)(age * 200u / span);
            cv_disc(x, clampi(y, 2, PIC_H - 3), age < 4410u ? 2 : 1, blend(C_GRAPH, C_SAND, fade));
        }
    }
    draw_chance(W);
    cv_blit(UI_LEFT, PIC_Y);
}

/* --- SEQ: MARKOV, the three tracks as rows of steps (the chosen one in a box): each step a bar as high as its note;
 * a step that played something else than recorded (FAITH under 100) gets a dot of what it played */
static void draw_seq_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t W = (int32_t)UI_WIDTH, rh = 21;
    for (uint32_t t = 0; t < NTRK; t++) {
        track_t *tr = &trk[t];
        int32_t y0 = (int32_t)t * rh, len = tr->len ? tr->len : 1, x0 = 2;
        int32_t most = 8;                       /* (the steps as wide as the longest track lets them) */
        for (uint32_t u = 0; u < NTRK; u++) if (trk[u].len > most && (trk[u].n || u == cur_trk)) most = trk[u].len;
        int32_t cw = (W - 4) / most;
        if (t == cur_trk) {
            uint16_t bc = rec_on ? C_RED : trk_colour[t];
            cv_rect(0, y0, W, 1, bc); cv_rect(0, y0 + rh - 2, W, 1, bc);
            cv_rect(0, y0, 1, rh - 1, bc); cv_rect(W - 1, y0, 1, rh - 1, bc);
        }
        if (!tr->n && !(rec_on && t == cur_trk)) {
            cv_text(6, y0 + 4, &UI_SMALL, "EMPTY", C_INK_DIM, C_BG);
            continue;
        }
        int32_t lo = 255, hi = 0;
        for (uint32_t i = 0; i < tr->n; i++) if (tr->tok[i]) { if (tr->tok[i] < lo) lo = tr->tok[i]; if (tr->tok[i] > hi) hi = tr->tok[i]; }
        if (hi - lo < 4) { lo -= 2; hi = lo + 4; }
        int32_t cur = trk_step_pub[t];
        for (int32_t s = 0; s < len && s < 32; s++) {
            int32_t x = x0 + s * cw;
            uint8_t tk = s < tr->n ? tr->tok[s] : 0, pl = tr->played[s];
            uint16_t c = s == cur ? C_INK : sieve_on(tr->sieve, (uint32_t)s) ? trk_colour[t] : blend(C_GRAPH, trk_colour[t], 90);
            if (tk) {
                int32_t h = 3 + (tk - lo) * (rh - 9) / (hi - lo);
                cv_rect(x, y0 + rh - 4 - h, cw - 2, h, c);
            } else cv_rect(x, y0 + rh - 5, cw - 2, 1, s == cur ? C_INK : C_RULE);
            if (pl && pl != tk && cur >= 0) {   /* (MARKOV played another note here) */
                int32_t h = 3 + (clampi(pl, lo, hi) - lo) * (rh - 9) / (hi - lo);
                cv_rect(x, y0 + rh - 5 - h, cw - 2, 2, C_DICE);
            }
        }
    }
    draw_chance(W);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_seq_rows(void)
{
    char v[16];
    track_t *tr = &trk[cur_trk % NTRK];
    uint16_t c = trk_colour[cur_trk % NTRK];
    fmt(v, tr->faith, "%");
    ui_row(0, "FAITH", tr->faith >= 100u ? "EXACT" : v, c);
    ui_row(1, "SIEVE", sieve_names[tr->sieve % SIEVES], c);
    fmt(v, tr->len, tr->len == 1u ? " STEP" : " STEPS");
    ui_row(2, "STEPS", v, c);
    ui_row(3, "RATE", rate_names[tr->rate % RATES], c);
}

/* --- GLO: the key, its scale on a keyboard */
static void draw_glo_pic(void)
{
    cv_begin(UI_WIDTH, PIC_H, C_BG);
    int32_t x = cv_text(0, 0, &UI_LARGE, pc_names[set.key % 12u], C_DICE, C_BG);
    cv_text(x + 8, 4, &UI_SMALL, scales[scale_now.scale].name, C_INK, C_BG);
    static const uint8_t white[7] = {0, 2, 4, 5, 7, 9, 11}, black[5] = {1, 3, 6, 8, 10};
    static const uint8_t black_at[5] = {1, 2, 4, 5, 6};
    int32_t ww = 14, y = 26, kh = 34;
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 7u; i++) {
            int32_t kx = (int32_t)(o * 7u + i) * (ww + 1);
            uint8_t in = scale_contains(white[i]), root = white[i] == set.key % 12u;
            cv_rect(kx, y, ww, kh, root ? C_DICE : in ? C_INK : C_INK_DIM);
        }
    for (uint32_t o = 0; o < 2u; o++)
        for (uint32_t i = 0; i < 5u; i++) {
            int32_t kx = (int32_t)(o * 7u + black_at[i]) * (ww + 1) - 5;
            uint8_t in = scale_contains(black[i]), root = black[i] == set.key % 12u;
            cv_rect(kx, y, 9, 20, C_BG);
            cv_rect(kx + 1, y, 7, 19, root ? C_DICE : in ? C_SKY : C_GRAPH);
        }
    if (set.pure) cv_text((int32_t)UI_WIDTH - text_w(&UI_SMALL, "PURE"), 13, &UI_SMALL, "PURE", C_DICE, C_BG);
    cv_blit(UI_LEFT, PIC_Y);
}

static void draw_glo_rows(void)
{
    char v[24];
    if (glo_page2) {
        put_str(put_num(v, set.concert, 1), " CENTS");
        ui_row(0, "CONCERT", set.concert ? v : "A = 440", set.concert ? C_DICE : C_INK);
        if (set.ch) fmt(v, set.ch, "");
        ui_row(1, "MIDI CH", set.ch ? v : "OMNI", C_INK);
        ui_row(2, "SYNC", set.sync_int ? "INTERNAL" : "AUTO", C_INK);
        ui_row(3, "", "", C_INK);
        return;
    }
    ui_row(0, "KEY", pc_names[set.key % 12u], C_DICE);
    const char *sn = scales[scale_now.scale].name;
    uint32_t len = 0;
    while (sn[len]) len++;
    ui_row(1, len > 12u ? "" : "SCALE", sn, C_INK);
    fmt(v, (int32_t)bpm_now(), clk_ext() ? " MIDI" : " BPM");
    ui_row(2, "TEMPO", v, C_INK);
    ui_row(3, "PURE", set.pure ? "ON" : "OFF", set.pure ? C_DICE : C_OFF);
}

/* ------------------------------------------------------------------------------------- knobs and keys */
static int32_t step_clamp(int32_t v, int32_t d, int32_t lo, int32_t hi)
{
    v += d;
    return v < lo ? lo : v > hi ? hi : v;
}

static void param_turn(uint8_t id, int32_t d)
{
    if (!d || id >= NPARAM) return;
    uint8_t before = pat.v[id];
    pat.v[id] = (uint8_t)step_clamp(before, d * pdef[id].step, pdef[id].lo, pdef[id].hi);
    if (id == PR_LFO_DEPTH && d > 0) pat.v[PR_LFO_ON] = 1;
    if (id == PR_VOICES && pat.v[id] != before) note_send(2, 0, 0, 0);
}

static int8_t knob_param(uint8_t page, uint32_t k)   /* the setting a knob turns on a page (-1: not a sound's) */
{
    switch (page) {
    case P_HOME: return (int8_t)(PR_WILD + k);
    case P_FX: return (int8_t)(PR_GRAINS + k);
    case P_EDIT: return (int8_t)(PR_DICE + k);
    case P_ENV: return (int8_t)(PR_ATK + k);
    case P_LFO: return (int8_t)(PR_LFO_TGT + k);
    case P_ARP: return (int8_t)(PR_DENSITY + k);
    default: return -1;
    }
}

static void edit_page(uint8_t page, const int32_t s[4])
{
    for (uint32_t k = 0; k < 4u; k++) {
        if (!s[k]) continue;
        int8_t id = knob_param(page, k);
        if (id >= 0) { param_turn((uint8_t)id, s[k]); continue; }
        if (page == P_SEQ) {
            track_t *tr = &trk[cur_trk % NTRK];
            if (k == 0) tr->faith = (uint8_t)step_clamp(tr->faith, s[k] * 2, 0, 100);
            if (k == 1) tr->sieve = (uint8_t)step_clamp(tr->sieve, s[k], 0, SIEVES - 1);
            if (k == 2) tr->len = (uint8_t)step_clamp(tr->len, s[k], 1, TRK_MAX);
            if (k == 3) tr->rate = (uint8_t)step_clamp(tr->rate, s[k], 0, RATES - 1);
        } else if (glo_page2) {
            if (k == 0) { set.concert = (int8_t)step_clamp(set.concert, s[k], -50, 50); held_publish(); }
            if (k == 1) { set.ch = (uint8_t)step_clamp(set.ch, s[k], 0, 16); midi_ch = set.ch; }
            if (k == 2) { set.sync_int = s[k] > 0; clock_set_sync(set.sync_int); }
        } else {
            if (k == 0) set.key = (uint8_t)((set.key + 120 + s[k]) % 12);
            if (k == 1) set.scale = (uint8_t)(((int32_t)set.scale + (int32_t)SCALE_COUNT * 4 + s[k]) % (int32_t)SCALE_COUNT);
            if (k == 2) { set.tempo = (uint8_t)step_clamp(set.tempo, s[k], 40, 240); clk_tempo = set.tempo; }
            if (k == 3) set.pure = s[k] > 0;
            scale_apply();
            held_publish();
        }
    }
}

static uint8_t button_page(uint32_t button)
{
    switch (button) {
    case BTN_HOME: return P_HOME;
    case BTN_FX: return P_FX;
    case BTN_EDIT: return P_EDIT;
    case BTN_ENV: return P_ENV;
    case BTN_LFO: return P_LFO;
    case BTN_ARP: return P_ARP;
    case BTN_SEQ: return P_SEQ;
    case BTN_GLO: return P_GLO;
    default: return 0xFF;
    }
}

static const char *page_title(uint8_t page, char *b)
{
    switch (page) {
    case P_HOME: return "ALEA";
    case P_FX: return "FX";
    case P_EDIT: return "EDIT";
    case P_ENV: return "ENV";
    case P_LFO: return pat.v[PR_LFO_ON] ? "LFO  ON" : "LFO  OFF";
    case P_ARP: return !pat.v[PR_ARP_ON] ? "CLOUD  OFF" : pat.v[PR_ARP_LATCH] ? "CLOUD  LATCH" : "CLOUD  ON";
    case P_SEQ: {
        char *p = put_str(b, "MARKOV ");
        *p++ = (char)('1' + cur_trk);
        *p = 0;
        if (rec_on) put_str(p, "  REC"); else if (clk_run) put_str(p, "  >");
        return b;
    }
    default: return glo_page2 ? "GLO  2" : "GLO";
    }
}

static uint16_t title_colour(uint8_t page)
{
    switch (page) {
    case P_HOME: return C_DICE;
    case P_ARP: return C_SAND;
    case P_SEQ: return rec_on ? C_RED : trk_colour[cur_trk % NTRK];
    default: return C_INK;
    }
}

static void draw_footer(uint8_t page)
{
    switch (page) {
    case P_HOME: ui_footer(hold_on ? "SEL: LET GO   HOLD SEL: STORM" : "SEL: HOLD   HOLD SEL: STORM", hold_on ? C_DICE : C_OFF); break;
    case P_FX: ui_footer("CHAOS: TAME .. RESTLESS", C_OFF); break;
    case P_EDIT: ui_footer("DICE: THE SHAPE OF THE STEPS", C_OFF); break;
    case P_ENV: ui_footer("EVERY VOICE, EVERY NOTE", C_OFF); break;
    case P_LFO: ui_footer("LFO: ON / OFF", C_OFF); break;
    case P_ARP: ui_footer(pat.v[PR_ARP_LATCH] ? "HOLD ARP: LATCH OFF" : "ARP: ON/OFF  HOLD: LATCH", C_OFF); break;
    case P_SEQ:
        if (rec_on) ui_footer(clk_run ? (rec_erase ? "ERASING: LET GO OF SEL" : "REC: DONE  HOLD SEL: ERASE") : "REC: DONE   SEL: A REST", C_RED);
        else ui_footer(trk[cur_trk % NTRK].n ? "SELECT: TRACK  HOLD SEQ: CLEAR" : "SELECT: TRACK   REC: RECORD", C_OFF);
        break;
    default: ui_footer(glo_page2 ? "GLO: KEY AND SCALE" : "KEYS: THE KEY  GLO: PAGE 2", C_OFF); break;
    }
}

#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
static uint32_t page_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(set.key); MIX(set.scale); MIX(set.pure); MIX(set.concert); MIX(set.octave); MIX(hold_on); MIX(cur_trk); MIX(rec_on); MIX(chance_pct);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    switch (page) {
    case P_HOME: MIX(wave_seq_pub >> 3); MIX(note_pub >> 4); break;
    case P_FX:
        for (uint32_t k = 0; k < NGR; k++) { MIX(gr_amp_pub[k] >> 5); MIX(gr_back_pub[k]); }
        MIX(dr_off_pub >> 11); MIX(pav_lev_pub >> 9);
        break;
    case P_LFO: MIX(lfo_ph_pub >> 25); MIX(lfo_now_pub >> 10); break;
    case P_ARP: MIX(held_seq); MIX(cl_clock >> 12); MIX(cl_hist_w); break;
    case P_SEQ:
        for (uint32_t t = 0; t < NTRK; t++) {
            MIX(trk_step_pub[t]); MIX(trk[t].n); MIX(trk[t].len); MIX(trk[t].sieve);
            for (uint32_t i = 0; i < TRK_MAX; i++) { MIX(trk[t].tok[i]); MIX(trk[t].played[i]); }
        }
        break;
    default: break;
    }
    return h;
}

static uint32_t row_state(uint8_t page)
{
    uint32_t h = 2166136261u;
    MIX(glo_page2); MIX(set.key); MIX(set.concert); MIX(set.pure); MIX(cur_trk);
    for (uint32_t i = 0; i < NPARAM; i++) MIX(pat.v[i]);
    if (page == P_SEQ) { track_t *tr = &trk[cur_trk % NTRK]; MIX(tr->faith); MIX(tr->sieve); MIX(tr->len); MIX(tr->rate); }
    if (page == P_GLO) { MIX(set.scale); MIX(set.tempo); MIX(set.ch); MIX(set.sync_int); MIX(bpm_now()); MIX(clk_ext()); }
    return h;
}
#undef MIX

static void draw_page(uint8_t page, uint8_t whole)
{
    int8_t base = knob_param(page, 0);
    switch (page) {
    case P_HOME: draw_home_pic(); break;
    case P_FX: draw_fx_pic(); break;
    case P_EDIT: draw_edit_pic(); break;
    case P_ENV: draw_env_pic(); break;
    case P_LFO: draw_lfo_pic(); break;
    case P_ARP: draw_arp_pic(); break;
    case P_SEQ: draw_seq_pic(); if (whole) draw_seq_rows(); return;
    default: draw_glo_pic(); if (whole) draw_glo_rows(); return;
    }
    if (!whole || base < 0) return;
    static const uint16_t fx_c[4] = {C_SAND, C_CORAL, C_LILAC, C_DICE};
    for (uint32_t k = 0; k < 4u; k++) {
        uint16_t c = page == P_FX ? fx_c[k] : page == P_ARP ? C_SAND : page == P_LFO ? C_INK : C_DICE;
        param_row(k, (uint8_t)(base + (int8_t)k), c);
    }
}

static uint32_t idle_ok;
static void app_idle(void) { if (idle_ok) midi_poll(1); }

/* ----------------------------------------------------------------------------------------------- the loop */
#define NBTN 18u
static void app_main(void)
{
    uint32_t held_since[NBTN] = {0};
    uint32_t long_done = 0, was_on_page = 0;
    uint8_t page = P_HOME, drawn_page = 0xFF, sel_stormed = 0;
    uint32_t prev_keys = 0, drawn_state = 0, drawn_rows = 0, drawn_footer = ~0u, title_state = ~0u, drawn_line = ~0u;
    static char msg[48];
#if !BOARD_SMK37
    uint8_t battery_drawn = UINT8_MAX;
#endif

    if (settings_load(&set, sizeof set) || set.ver != SET_VER) {
        set.ver = SET_VER; set.ch = 0; set.sync_int = 0; set.tempo = 100; set.key = 0; set.scale = 4;
        set.pure = 0; set.octave = 0; set.concert = 0;
    }
    if (set.ch > 16u) set.ch = 0;
    if (set.tempo < 40u || set.tempo > 240u) set.tempo = 100;
    if (set.key > 11u) set.key = 0;
    if (set.scale >= SCALE_COUNT) set.scale = 4;
    if (set.octave < -2 || set.octave > 2) set.octave = 0;
    if (set.concert < -50 || set.concert > 50) set.concert = 0;
    set.sync_int &= 1u;
    set.pure &= 1u;
    midi_ch = set.ch;
    clk_tempo = set.tempo;
    clock_set_sync(set.sync_int);
    scale_apply();
    presets_init();
    preset_load(0);
    sound_publish();

    draw_boot_logo();
    uint32_t boot_started = fm1_ms;
    for (;;) {
        if (mirror_poll()) drawn_page = 0xFF;
        if (backup_poll()) { platform_poll(); continue; }
        platform_poll();
        clock_poll();
        uint32_t now = fm1_ms, rel;
        uint32_t b = fm1_input_edges(&rel);
        uint32_t held_b = fm1_in.buttons;

        /* ---- buttons: pages on press; holds; taps on release */
        for (uint32_t i = 0; i < NBTN; i++) {
            uint32_t bit = 1u << i;
            if (b & bit) {
                held_since[i] = now;
                long_done &= ~bit;
                uint8_t to = button_page(i);
                if (to != 0xFF) {
                    if (page == to) was_on_page |= bit; else was_on_page &= ~bit;
                    page = to;
                }
                if (i == BTN_OCT_DOWN || i == BTN_OCT_UP) {
                    set.octave = (int8_t)step_clamp(set.octave, i == BTN_OCT_UP ? 1 : -1, -2, 2);
                    char *p = put_str(msg, "OCTAVE ");
                    if (set.octave) put_num(p, set.octave, 1); else put_str(p, "0");
                    say(msg);
                }
                if (i == BTN_SEL) sel_stormed = 0;
            }
            /* SEL held: STORM, for as long as it is held */
            if (i == BTN_SEL && (held_b & bit) && rec_on && clk_run && now - held_since[i] >= PUSH_MS) {
                if (!sel_stormed) say("ERASING THE STEPS IT PASSES");
                sel_stormed = 2;                /* (2: erasing, not a STORM) */
                rec_erase = 1;
            }
            else if (i == BTN_SEL && (held_b & bit) && !rec_on && now - held_since[i] >= PUSH_MS) {
                if (!sel_stormed) say("STORM");
                sel_stormed = 1;
                storm_on = 1;
            }
            if ((held_b & bit) && !(long_done & bit) && now - held_since[i] >= LONG_MS && !(b & bit)) {
                if (i == BTN_SEQ && page == P_SEQ) {
                    long_done |= bit;
                    track_clear(cur_trk);
                    char *p = put_str(msg, "TRACK ");
                    *p++ = (char)('1' + cur_trk);
                    put_str(p, " CLEARED");
                    say(msg);
                }
                if (i == BTN_REC) {
                    long_done |= bit;
                    rec_on = 0;
                    rec_erase = 0;
                    for (uint32_t t = 0; t < NTRK; t++) track_clear(t);
                    say("ALL THREE TRACKS CLEARED");
                }
                if (i == BTN_ARP) {
                    long_done |= bit;
                    pat.v[PR_ARP_LATCH] = !pat.v[PR_ARP_LATCH];
                    if (pat.v[PR_ARP_LATCH]) { pat.v[PR_ARP_ON] = 1; say("CLOUD LATCH: LET GO, IT GOES ON"); }
                    else { arp_unlatch(); say("CLOUD LATCH OFF"); }
                }
            }
            if ((rel & bit) && !(long_done & bit)) {
                if (i == BTN_GLO && (was_on_page & bit)) glo_page2 = !glo_page2;
                if (i == BTN_LFO && (was_on_page & bit)) { pat.v[PR_LFO_ON] = !pat.v[PR_LFO_ON]; say(pat.v[PR_LFO_ON] ? "LFO ON" : "LFO OFF"); }
                if (i == BTN_ARP && (was_on_page & bit)) {
                    all_off();
                    pat.v[PR_ARP_ON] = !pat.v[PR_ARP_ON];
                    say(pat.v[PR_ARP_ON] ? "CLOUD ON: HOLD KEYS" : "CLOUD OFF");
                }
                if (i == BTN_PLAY) clock_toggle();
                if (i == BTN_REC) {
                    rec_set(!rec_on);
                    if (rec_on) page = P_SEQ;
                    char *p = put_str(msg, rec_on ? "REC TRACK " : "RECORDED TRACK ");
                    *p++ = (char)('1' + cur_trk);
                    *p = 0;
                    if (rec_on) put_str(p, clk_run ? ": ADD NOTES" : ": NOTE BY NOTE");
                    if (!rec_on) rec_erase = 0;
                    say(msg);
                }
                if (i == BTN_SEL) {
                    if (sel_stormed == 2u) { rec_erase = 0; sel_stormed = 0; say("REC: ADDING NOTES"); }
                    else if (sel_stormed) { storm_on = 0; sel_stormed = 0; say("THE STORM PASSES"); }
                    else if (rec_on && !clk_run) { rec_note(REC_REST); say("A REST"); }
                    else hold_set(!hold_on);
                }
            }
        }
        if (b & (1u << BTN_SAVE)) {             /* SAVE: the sound into a USER slot, and the settings */
            uint8_t slot = preset >= FACTORY ? preset : last_user;
            store.user[slot - FACTORY] = pat;
            store.magic = PRESET_MAGIC;
            note_send(2, 0, 0, 0);
            int ok = blob_save(PRESET_BLOB, &store, sizeof store) >= 0;
            settings_save(&set, sizeof set);
            preset = last_user = slot;
            char *p = put_str(msg, ok ? "SAVED TO " : "COULD NOT SAVE ");
            preset_name(slot, p);
            say(msg);
        }

        /* ---- encoders: SELECT the track; ALGORITHM: CHANCE; PRESETS a sound */
        int32_t e = fm1_enc_take(ENC_SELECT);
        if (e) {
            cur_trk = (uint8_t)step_clamp(cur_trk, e, 0, NTRK - 1);
            if (rec_on) rec_track = cur_trk;
            page = P_SEQ;
            char *p = put_str(msg, "TRACK ");
            *p++ = (char)('1' + cur_trk);
            *p = 0;
            say(msg);
        }
        e = fm1_enc_take(ENC_ALGORITHM);           /* CHANCE: how many of the CLOUD's and MARKOV's notes play */
        if (e) {
            chance_pct = (uint32_t)step_clamp((int32_t)chance_pct, e * 5, 0, 100);
            char *p = put_num(put_str(msg, "CHANCE "), (int32_t)chance_pct, 0);
            put_str(p, chance_pct >= 100u ? "%: EVERY NOTE" : chance_pct ? "%" : "%: SILENCE");
            say(msg);
        }
        e = fm1_enc_take(ENC_PRESETS);
        if (e) {
            note_send(2, 0, 0, 0);
            preset_load((uint8_t)step_clamp(preset, e, 0, FACTORY + USERS - 1));
            preset_name(preset, msg);
            say(msg);
        }
        int32_t steps[4];
        for (uint32_t k = 0; k < 4; k++) steps[k] = fm1_enc_take(ENC_KNOB1 + k);
        if (steps[0] || steps[1] || steps[2] || steps[3]) edit_page(page, steps);

        /* ---- the keys: a note each, the scale in it */
        uint32_t keys = fm1_in.notes, down = keys & ~prev_keys, up = prev_keys & ~keys;
        prev_keys = keys;
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t note = lowest_note() + (int32_t)k;
            if (up >> k & 1u) play(0, (uint8_t)note);
            if (down >> k & 1u) {
                if (page == P_GLO) {
                    glo_key((uint8_t)note);
                    put_str(put_str(msg, "KEY "), pc_names[set.key % 12u]);
                    say(msg);
                } else play(1, (uint8_t)note);
            }
        }

        midi_poll(0);
        /* REC: note by note while PLAY is stopped, over the steps while it runs */
        rec_live = rec_on && clk_run;
        rec_step = rec_on && !clk_run;
        sound_publish();
        if (message && now - message_at > 1500u && !sel_stormed) message = 0;

        /* ---- LEDs: the keys held lit; the scale's notes glow. SEL: lit in a STORM, glowing with HOLD */
        for (uint32_t k = 0; k < 27u; k++) {
            int32_t n = lowest_note() + (int32_t)k, pc = (n + 1200) % 12;
            fm1_led_key(KEY_LED(k), keys >> k & 1u);
            fm1_led_key_glow(KEY_LED(k), scale_contains((uint8_t)pc));
        }
        static uint32_t beat_seen, beat_t;
        if (clk_ui_beat != beat_seen) { beat_seen = clk_ui_beat; beat_t = now; }
        fm1_led_key(BTN_FX, page == P_FX);
        fm1_led_key_glow(BTN_FX, pat.v[PR_GRAINS] || pat.v[PR_DRIFT] || pat.v[PR_PAV]);
        fm1_led_key(BTN_SEL, storm_on);
        fm1_led_key_glow(BTN_SEL, hold_on);
        fm1_led_key(BTN_OCT_UP, set.octave > 0);
        fm1_led_key(BTN_OCT_DOWN, set.octave < 0);
        fm1_led_key(BTN_PLAY, clk_run && now - beat_t > 90u);
        fm1_led_key(BTN_REC, rec_on && (now / 300u) % 2u == 0);
        fm1_led_key(BTN_HOME, page == P_HOME || lim_pub < 26000);
        fm1_led_key(BTN_SEQ, page == P_SEQ);
        fm1_led_key_glow(BTN_SEQ, trk[0].n || trk[1].n || trk[2].n);
        fm1_led_key(BTN_EDIT, page == P_EDIT);
        fm1_led_key(BTN_ENV, page == P_ENV);
        fm1_led_key(BTN_LFO, page == P_LFO);
        fm1_led_key_glow(BTN_LFO, pat.v[PR_LFO_ON] && pat.v[PR_LFO_DEPTH]);
        fm1_led_key(BTN_ARP, page == P_ARP);
        fm1_led_key_glow(BTN_ARP, pat.v[PR_ARP_ON]);
        fm1_led_key(BTN_GLO, page == P_GLO);
        fm1_led_key(BTN_SAVE, message && message == msg && now - message_at < 1500u && preset >= FACTORY);

        /* ---- the screen */
        if (drawn_page == 0xFF && now - boot_started < BOOT_LOGO_MS && !b && !keys) continue;
        idle_ok = 1;
        uint8_t whole = page != drawn_page;
        if (whole) {
            lcd_fill(0, 0, 240, 240, C_BG);
            ui_divider(40, C_RULE);
            ui_divider(211, C_RULE);
            drawn_page = page;
            drawn_footer = drawn_line = title_state = ~0u;
#if !BOARD_SMK37
            battery_drawn = UINT8_MAX - 1u;
#endif
        }
        char tb[32];
        const char *title = page_title(page, tb);
        uint32_t ts = 2166136261u;
        for (const char *c = title; *c; c++) ts = (ts ^ (uint8_t)*c) * 16777619u;
        ts ^= (uint32_t)page << 24 ^ (uint32_t)title_colour(page) * 31u;
        if (ts != title_state) {
            lcd_fill(UI_LEFT, 10, UI_WIDTH - UI_BATTERY_WIDTH - 4u, 26, C_BG);
            ui_text(UI_LEFT, 13, UI_WIDTH - UI_BATTERY_WIDTH - 8u, &UI_LARGE, title, title_colour(page), 0);
            title_state = ts;
        }
        uint32_t vs = 0;
        for (uint32_t i = 0; i < NVOI; i++) vs = vs << 1 | (voice_pub[i] >= 0);
        uint32_t ls = (uint32_t)(out_lev_pub >> 9) ^ (uint32_t)preset << 12 ^ (uint32_t)hold_on << 17 ^ (uint32_t)(storm_pub > 4000) << 18 ^
                      vs << 19 ^ (uint32_t)(lim_pub < 30000) << 26 ^ (uint32_t)page << 27 ^ (uint32_t)pat.v[PR_VOICES] << 29;
        if (ls != drawn_line) { draw_sound_line(); drawn_line = ls; }
        uint32_t ps = page_state(page), rs = row_state(page);
        if (whole || ps != drawn_state || rs != drawn_rows) {
            draw_page(page, whole || rs != drawn_rows);
            drawn_state = ps;
            drawn_rows = rs;
        }
        uint32_t fs = (uint32_t)(uintptr_t)message ^ message_at * 31u ^ (uint32_t)page << 3 ^ (uint32_t)pat.v[PR_ARP_ON] << 9 ^
                      (uint32_t)rec_on << 10 ^ (uint32_t)glo_page2 << 13 ^ (uint32_t)hold_on << 14 ^
                      (uint32_t)clk_run << 15 ^ (uint32_t)rec_erase << 18 ^ (uint32_t)(trk[cur_trk % NTRK].n != 0) << 16 ^ (uint32_t)pat.v[PR_ARP_LATCH] << 17;
        if (fs != drawn_footer) {
            if (message) ui_footer(message, C_INK); else draw_footer(page);
            drawn_footer = fs;
        }
#if !BOARD_SMK37
        uint8_t battery_level = read_battery_level(now);
        if (battery_drawn != battery_level) { draw_battery(battery_level); battery_drawn = battery_level; }
#endif
        idle_ok = 0;
    }
}
