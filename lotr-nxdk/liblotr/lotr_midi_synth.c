/****************************************************************************
    lotr_midi_synth.c
    Lightweight zero-dependency Standard MIDI File (SMF 0/1) 2-operator FM
    synthesizer designed for Original Xbox (nxdk) without SDL2_mixer.

    - Parses SMF Format 0 & Format 1 (MThd / MTrk) directly from memory
    - Supports running status, tempo meta events, loop restart, program
      changes, channel volume/expression, pitch bend, and drum channel 10
    - Fixed-point integer hot path (no malloc, no sinf per sample)
*****************************************************************************/
#include "lotr_midi_synth.h"
#include <string.h>

#define MIDI_MAX_TRACKS   16
#define MIDI_NUM_CHANNELS 16
#define MIDI_MAX_VOICES   16
#define SINE_TAB_SIZE     256
#define SINE_TAB_MASK     (SINE_TAB_SIZE - 1)
#define PHASE_SHIFT       24 /* 32-bit phase accumulator -> top 8 bits index sine table */

typedef struct {
    const Uint8 *start;
    const Uint8 *end;
    const Uint8 *pos;
    Uint32 next_tick;
    Uint8 running_status;
    Uint8 active;
} MidiTrack;

typedef struct {
    Uint8 program;
    Uint8 volume;     /* CC7 (0..127) */
    Uint8 expression; /* CC11 (0..127) */
    Sint16 bend;      /* -8192..+8191 */
} MidiChannel;

typedef struct {
    Uint16 mod_ratio_q8;  /* modulator frequency multiplier in Q8.8 (256 = 1.0x) */
    Uint16 mod_index_q8;  /* modulation depth in Q8.8 */
    Uint16 attack_step;   /* envelope rise per sample (out of 65535) */
    Uint16 decay_step;    /* envelope fall toward sustain (out of 65535) */
    Uint16 sustain_level; /* 0..65535 */
    Uint16 release_step;  /* envelope fall on note-off (out of 65535) */
} FmPatch;

enum {
    ENV_OFF = 0,
    ENV_ATTACK,
    ENV_DECAY,
    ENV_SUSTAIN,
    ENV_RELEASE
};

typedef struct {
    Uint8 active;
    Uint8 is_drum;
    Uint8 channel;
    Uint8 note;
    Uint8 velocity;
    Uint8 env_stage;
    Uint8 patch_idx;
    Uint32 age;
    Uint32 carrier_phase;
    Uint32 mod_phase;
    Uint32 base_inc;
    Sint32 env_level; /* 0..65535 */
} FmVoice;

/* ---------- Lookup tables & global synth state ---------- */

static int s_sample_rate = 22050;
static int s_master_vol = 70; /* 0..100 */
static Uint32 s_note_inc[128];
static Uint32 s_lfsr = 0xACE1u;
static int s_initialized = 0;

/* Precomputed 256-entry signed 16-bit sine table (zero libm / floating point) */
static const Sint16 s_sine_tab[SINE_TAB_SIZE] = {
         0,    804,   1608,   2410,   3212,   4011,   4808,   5602,   6393,   7179,   7962,   8739,   9512,  10278,  11039,  11793,
     12539,  13279,  14010,  14732,  15446,  16151,  16846,  17530,  18204,  18868,  19519,  20159,  20787,  21403,  22005,  22594,
     23170,  23731,  24279,  24811,  25329,  25832,  26319,  26790,  27245,  27683,  28105,  28510,  28898,  29268,  29621,  29956,
     30273,  30571,  30852,  31113,  31356,  31580,  31785,  31971,  32137,  32285,  32412,  32521,  32609,  32678,  32728,  32757,
     32767,  32757,  32728,  32678,  32609,  32521,  32412,  32285,  32137,  31971,  31785,  31580,  31356,  31113,  30852,  30571,
     30273,  29956,  29621,  29268,  28898,  28510,  28105,  27683,  27245,  26790,  26319,  25832,  25329,  24811,  24279,  23731,
     23170,  22594,  22005,  21403,  20787,  20159,  19519,  18868,  18204,  17530,  16846,  16151,  15446,  14732,  14010,  13279,
     12539,  11793,  11039,  10278,   9512,   8739,   7962,   7179,   6393,   5602,   4808,   4011,   3212,   2410,   1608,    804,
         0,   -804,  -1608,  -2410,  -3212,  -4011,  -4808,  -5602,  -6393,  -7179,  -7962,  -8739,  -9512, -10278, -11039, -11793,
    -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159, -20787, -21403, -22005, -22594,
    -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956,
    -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
    -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580, -31356, -31113, -30852, -30571,
    -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683, -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731,
    -23170, -22594, -22005, -21403, -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
    -12539, -11793, -11039, -10278,  -9512,  -8739,  -7962,  -7179,  -6393,  -5602,  -4808,  -4011,  -3212,  -2410,  -1608,   -804,
};

/* Precomputed MIDI note phase increments at 22050 Hz (A4 = 440 Hz, note 69) */
static const Uint32 s_note_inc_22050[128] = {
    1592507u, 1687203u, 1787529u, 1893821u, 2006434u, 2125742u, 2252146u, 2386065u,
    2527948u, 2678268u, 2837526u, 3006254u, 3185015u, 3374406u, 3575058u, 3787642u,
    4012867u, 4251485u, 4504291u, 4772130u, 5055896u, 5356535u, 5675051u, 6012507u,
    6370030u, 6748811u, 7150117u, 7575285u, 8025735u, 8502970u, 9008582u, 9544261u,
    10111792u, 10713070u, 11350103u, 12025015u, 12740059u, 13497623u, 14300233u, 15150569u,
    16051469u, 17005939u, 18017165u, 19088521u, 20223584u, 21426141u, 22700205u, 24050030u,
    25480119u, 26995246u, 28600467u, 30301139u, 32102938u, 34011878u, 36034330u, 38177043u,
    40447168u, 42852281u, 45400411u, 48100060u, 50960238u, 53990491u, 57200933u, 60602278u,
    64205876u, 68023757u, 72068660u, 76354085u, 80894335u, 85704563u, 90800821u, 96200119u,
    101920476u, 107980983u, 114401866u, 121204555u, 128411753u, 136047513u, 144137319u, 152708170u,
    161788671u, 171409126u, 181601643u, 192400238u, 203840952u, 215961966u, 228803732u, 242409110u,
    256823506u, 272095026u, 288274639u, 305416341u, 323577341u, 342818251u, 363203285u, 384800477u,
    407681904u, 431923931u, 457607465u, 484818220u, 513647012u, 544190053u, 576549277u, 610832681u,
    647154683u, 685636503u, 726406571u, 769600953u, 815363807u, 863847862u, 915214929u, 969636441u,
    1027294024u, 1088380105u, 1153098554u, 1221665363u, 1294309365u, 1371273005u, 1452813141u, 1539201906u,
    1630727614u, 1727695724u, 1830429858u, 1939272882u, 2054588048u, 2147483647u, 2147483647u, 2147483647u,
};

/* Classic fantasy RPG FM patches (OPL2-inspired warm envelopes) */
static const FmPatch s_patches[8] = {
    /* 0: Piano / Harpsichord pluck */
    { 512, 240, 12000, 14, 18000, 48 },
    /* 1: Harp / Lute / Guitar */
    { 256, 200, 9000,  18, 8000,  36 },
    /* 2: Organ / Choir pad */
    { 512, 110, 600,   6,  52000, 22 },
    /* 3: Strings / Warm pad */
    { 256, 130, 140,   4,  48000, 14 },
    /* 4: Flute / Ocarina / Woodwind */
    { 256, 70,  420,   8,  50000, 32 },
    /* 5: Brass / Horn */
    { 256, 360, 520,   10, 42000, 28 },
    /* 6: Bass */
    { 256, 260, 4000,  12, 26000, 40 },
    /* 7: Bell / Chime / Celeste */
    { 896, 310, 14000, 10, 6000,  16 },
};

static const Uint8 *s_midi_data = NULL;
static int s_midi_size = 0;
static int s_loop = 0;
static int s_playing = 0;

static Uint16 s_division = 240;     /* ticks per quarter note */
static Uint32 s_tempo_us = 500000u; /* microseconds per quarter note (120 BPM) */
static Uint32 s_tick_accum = 0;     /* fractional tick accumulator (Q16.16) */
static Uint32 s_cur_tick = 0;
static Uint32 s_voice_age = 0;
static int s_num_tracks = 0;

static MidiTrack s_tracks[MIDI_MAX_TRACKS];
static MidiChannel s_channels[MIDI_NUM_CHANNELS];
static FmVoice s_voices[MIDI_MAX_VOICES];

/* ---------- Helpers ---------- */

static Uint16
read_be16(const Uint8 *p)
{
    return (Uint16)(((Uint16)p[0] << 8) | (Uint16)p[1]);
}

static Uint32
read_be32(const Uint8 *p)
{
    return ((Uint32)p[0] << 24) | ((Uint32)p[1] << 16) |
           ((Uint32)p[2] << 8) | (Uint32)p[3];
}

static int
read_vlq(MidiTrack *tr, Uint32 *out)
{
    Uint32 val = 0;
    int count = 0;
    while (tr->pos < tr->end && count < 4) {
        Uint8 b = *tr->pos++;
        val = (val << 7) | (Uint32)(b & 0x7Fu);
        count++;
        if ((b & 0x80u) == 0) {
            *out = val;
            return 1;
        }
    }
    return 0;
}

static Uint8
program_to_patch(Uint8 prog)
{
    if (prog < 8)   return 0; /* Piano */
    if (prog < 16)  return 7; /* Chromatic percussion / Bells */
    if (prog < 24)  return 2; /* Organ */
    if (prog < 32)  return 1; /* Guitar / Lute */
    if (prog < 40)  return 6; /* Bass */
    if (prog < 48)  return 1; /* Harp / Strings pluck */
    if (prog < 56)  return 3; /* Ensemble strings / Choir */
    if (prog < 64)  return 5; /* Brass */
    if (prog < 80)  return 4; /* Reed / Pipe / Flute */
    if (prog < 96)  return 3; /* Synth pad */
    if (prog < 104) return 7; /* Effects / Chimes */
    return 1;                 /* Ethnic / Plucked fallback */
}

static void
build_tables(int sample_rate)
{
    int i;
    if (sample_rate < 8000)
        sample_rate = 8000;
    s_sample_rate = sample_rate;

    for (i = 0; i < 128; ++i) {
        if (s_sample_rate == 22050) {
            s_note_inc[i] = s_note_inc_22050[i];
        } else {
            Uint64 scaled = ((Uint64)s_note_inc_22050[i] * 22050ULL) / (Uint64)s_sample_rate;
            if (scaled > 2147483647ULL)
                scaled = 2147483647ULL;
            s_note_inc[i] = (Uint32)scaled;
        }
    }

    s_initialized = 1;
}

static void
reset_channels_and_voices(void)
{
    int i;
    for (i = 0; i < MIDI_NUM_CHANNELS; ++i) {
        s_channels[i].program = 0;
        s_channels[i].volume = 100;
        s_channels[i].expression = 127;
        s_channels[i].bend = 0;
    }
    memset(s_voices, 0, sizeof(s_voices));
}

static void
reset_tracks_from_buffer(void)
{
    const Uint8 *p;
    const Uint8 *end;
    int t;
    Uint16 ntrks;

    s_tempo_us = 500000u;
    s_cur_tick = 0;
    s_tick_accum = 0;
    s_num_tracks = 0;
    memset(s_tracks, 0, sizeof(s_tracks));
    reset_channels_and_voices();

    if (!s_midi_data || s_midi_size < 14)
        return;

    p = s_midi_data;
    end = s_midi_data + s_midi_size;

    ntrks = read_be16(p + 10);
    s_division = read_be16(p + 12);
    if (s_division == 0 || (s_division & 0x8000u))
        s_division = 240; /* fallback if SMPTE or zero */

    p += 8 + read_be32(p + 4);

    for (t = 0; t < (int)ntrks && t < MIDI_MAX_TRACKS && p + 8 <= end; ++t) {
        Uint32 chunk_len = read_be32(p + 4);
        const Uint8 *chunk_start = p + 8;
        const Uint8 *chunk_end = chunk_start + chunk_len;
        if (chunk_end > end)
            chunk_end = end;

        if (memcmp(p, "MTrk", 4) == 0 && chunk_start < chunk_end) {
            MidiTrack *tr = &s_tracks[s_num_tracks];
            Uint32 delta = 0;
            tr->start = chunk_start;
            tr->pos = chunk_start;
            tr->end = chunk_end;
            tr->running_status = 0;
            if (read_vlq(tr, &delta)) {
                tr->next_tick = delta;
                tr->active = 1;
                s_num_tracks++;
            }
        }
        p = chunk_end;
    }
}

/* ---------- Voice allocation & events ---------- */

static void
note_on(Uint8 ch, Uint8 note, Uint8 vel)
{
    int i, slot = -1;
    Uint32 oldest = 0xFFFFFFFFu;
    FmVoice *v;

    if (vel == 0) {
        /* MIDI Note On with velocity 0 acts as Note Off */
        for (i = 0; i < MIDI_MAX_VOICES; ++i) {
            if (s_voices[i].active &&
                s_voices[i].channel == ch &&
                s_voices[i].note == note &&
                s_voices[i].env_stage != ENV_RELEASE) {
                s_voices[i].env_stage = ENV_RELEASE;
            }
        }
        return;
    }

    /* Reuse matching active voice, otherwise first free, otherwise oldest */
    for (i = 0; i < MIDI_MAX_VOICES; ++i) {
        if (!s_voices[i].active) {
            slot = i;
            break;
        }
        if (s_voices[i].channel == ch && s_voices[i].note == note) {
            slot = i;
            break;
        }
        if (s_voices[i].age < oldest) {
            oldest = s_voices[i].age;
            slot = i;
        }
    }
    if (slot < 0)
        slot = 0;

    v = &s_voices[slot];
    v->active = 1;
    v->is_drum = (ch == 9);
    v->channel = ch;
    v->note = note & 0x7Fu;
    v->velocity = vel & 0x7Fu;
    v->env_stage = ENV_ATTACK;
    v->patch_idx = program_to_patch(s_channels[ch].program);
    v->age = ++s_voice_age;
    v->carrier_phase = 0;
    v->mod_phase = 0;
    v->base_inc = s_note_inc[v->note];
    v->env_level = v->is_drum ? 65535 : 0;
}

static void
note_off(Uint8 ch, Uint8 note)
{
    int i;
    for (i = 0; i < MIDI_MAX_VOICES; ++i) {
        if (s_voices[i].active &&
            s_voices[i].channel == ch &&
            s_voices[i].note == note &&
            s_voices[i].env_stage != ENV_RELEASE) {
            s_voices[i].env_stage = ENV_RELEASE;
        }
    }
}

static void
all_notes_off_channel(Uint8 ch, int immediate)
{
    int i;
    for (i = 0; i < MIDI_MAX_VOICES; ++i) {
        if (!s_voices[i].active || s_voices[i].channel != ch)
            continue;
        if (immediate) {
            s_voices[i].active = 0;
            s_voices[i].env_stage = ENV_OFF;
        } else {
            s_voices[i].env_stage = ENV_RELEASE;
        }
    }
}

static void
process_track_events(MidiTrack *tr)
{
    while (tr->active && tr->next_tick <= s_cur_tick) {
        Uint8 status;
        Uint8 d1 = 0, d2 = 0;
        Uint32 delta = 0;

        if (tr->pos >= tr->end) {
            tr->active = 0;
            return;
        }

        if (*tr->pos & 0x80u) {
            status = *tr->pos++;
            if (status < 0xF0u)
                tr->running_status = status;
        } else {
            status = tr->running_status;
        }

        if (status == 0xFFu) {
            /* Meta event */
            Uint8 meta_type;
            Uint32 len = 0;
            if (tr->pos >= tr->end) {
                tr->active = 0;
                return;
            }
            meta_type = *tr->pos++;
            if (!read_vlq(tr, &len) || tr->pos + len > tr->end) {
                tr->active = 0;
                return;
            }
            if (meta_type == 0x2Fu) {
                /* End of track */
                tr->active = 0;
                return;
            } else if (meta_type == 0x51u && len == 3) {
                /* Set tempo (microseconds per quarter note) */
                Uint32 t = ((Uint32)tr->pos[0] << 16) |
                           ((Uint32)tr->pos[1] << 8) |
                           (Uint32)tr->pos[2];
                if (t >= 20000u && t <= 5000000u)
                    s_tempo_us = t;
            }
            tr->pos += len;
        } else if (status == 0xF0u || status == 0xF7u) {
            /* SysEx event */
            Uint32 len = 0;
            if (!read_vlq(tr, &len) || tr->pos + len > tr->end) {
                tr->active = 0;
                return;
            }
            tr->pos += len;
        } else {
            Uint8 type = status & 0xF0u;
            Uint8 ch = status & 0x0Fu;

            if (type == 0xC0u || type == 0xD0u) {
                if (tr->pos >= tr->end) { tr->active = 0; return; }
                d1 = *tr->pos++;
                if (type == 0xC0u)
                    s_channels[ch].program = d1 & 0x7Fu;
            } else if (type >= 0x80u && type <= 0xE0u) {
                if (tr->pos + 1 >= tr->end) { tr->active = 0; return; }
                d1 = *tr->pos++;
                d2 = *tr->pos++;

                switch (type) {
                    case 0x80u:
                        note_off(ch, d1 & 0x7Fu);
                        break;
                    case 0x90u:
                        note_on(ch, d1 & 0x7Fu, d2 & 0x7Fu);
                        break;
                    case 0xB0u:
                        if (d1 == 7)
                            s_channels[ch].volume = d2 & 0x7Fu;
                        else if (d1 == 11)
                            s_channels[ch].expression = d2 & 0x7Fu;
                        else if (d1 == 120)
                            all_notes_off_channel(ch, 1);
                        else if (d1 == 121) {
                            s_channels[ch].expression = 127;
                            s_channels[ch].bend = 0;
                        } else if (d1 == 123)
                            all_notes_off_channel(ch, 0);
                        break;
                    case 0xE0u:
                        s_channels[ch].bend = (Sint16)(((int)(d2 & 0x7Fu) << 7) | (int)(d1 & 0x7Fu)) - 8192;
                        break;
                    default:
                        break;
                }
            } else {
                tr->active = 0;
                return;
            }
        }

        if (!read_vlq(tr, &delta)) {
            tr->active = 0;
            return;
        }
        tr->next_tick += delta;
    }
}

static void
advance_midi_tick(void)
{
    int i, any_active = 0;
    /* Q16.16 ticks per sample = (division * 1e6 / tempo_us) / sample_rate * 65536 */
    Uint64 numer = (Uint64)s_division * 1000000ULL * 65536ULL;
    Uint64 denom = (Uint64)s_tempo_us * (Uint64)s_sample_rate;
    Uint32 inc_q16 = (denom > 0) ? (Uint32)(numer / denom) : 1u;

    s_tick_accum += inc_q16;
    if (s_tick_accum < 65536u)
        return;

    s_cur_tick += (s_tick_accum >> 16);
    s_tick_accum &= 0xFFFFu;

    for (i = 0; i < s_num_tracks; ++i) {
        if (s_tracks[i].active) {
            process_track_events(&s_tracks[i]);
            if (s_tracks[i].active)
                any_active = 1;
        }
    }

    if (!any_active) {
        if (s_loop) {
            reset_tracks_from_buffer();
        } else {
            s_playing = 0;
        }
    }
}

static Sint32
next_noise(void)
{
    /* Fast Galois LFSR returning signed 16-bit noise */
    Uint32 lsb = s_lfsr & 1u;
    s_lfsr >>= 1;
    if (lsb)
        s_lfsr ^= 0xB400u;
    return (Sint32)(s_lfsr & 0xFFFFu) - 32768;
}

/* ---------- Public API ---------- */

void
lotr_midi_synth_init(int sample_rate)
{
    build_tables(sample_rate);
    lotr_midi_synth_stop();
}

void
lotr_midi_synth_set_volume(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    s_master_vol = percent;
}

int
lotr_midi_synth_play(const Uint8 *data, int size, int loop)
{
    if (!s_initialized)
        build_tables(22050);

    if (!data || size < 14 || memcmp(data, "MThd", 4) != 0)
        return 0;

    s_midi_data = data;
    s_midi_size = size;
    s_loop = loop ? 1 : 0;
    reset_tracks_from_buffer();

    if (s_num_tracks == 0) {
        s_playing = 0;
        return 0;
    }

    s_playing = 1;
    return 1;
}

void
lotr_midi_synth_stop(void)
{
    s_playing = 0;
    s_midi_data = NULL;
    s_midi_size = 0;
    s_num_tracks = 0;
    memset(s_tracks, 0, sizeof(s_tracks));
    memset(s_voices, 0, sizeof(s_voices));
}

int
lotr_midi_synth_is_playing(void)
{
    return s_playing;
}

int
lotr_midi_synth_next_sample(void)
{
    int i;
    Sint32 acc = 0;

    if (!s_playing)
        return 0;

    advance_midi_tick();

    for (i = 0; i < MIDI_MAX_VOICES; ++i) {
        FmVoice *v = &s_voices[i];
        const FmPatch *p;
        MidiChannel *ch;
        Sint32 sample = 0;
        Sint32 gain;

        if (!v->active)
            continue;

        p = &s_patches[v->patch_idx];
        ch = &s_channels[v->channel];

        if (v->is_drum) {
            /* Percussion synthesis: kick / snare / hi-hat */
            if (v->note == 35 || v->note == 36) {
                v->carrier_phase += v->base_inc;
                sample = s_sine_tab[(v->carrier_phase >> PHASE_SHIFT) & SINE_TAB_MASK];
                v->env_level -= 48;
            } else if (v->note == 38 || v->note == 40) {
                sample = next_noise() >> 1;
                v->env_level -= 64;
            } else {
                sample = next_noise() >> 2;
                v->env_level -= 180;
            }
            if (v->env_level <= 0) {
                v->active = 0;
                continue;
            }
        } else {
            /* 2-operator FM voice with gentle pitch-bend support */
            Uint32 c_inc = v->base_inc;
            Uint32 m_inc;
            Sint32 mod_sig;
            Uint32 car_idx;

            if (ch->bend != 0) {
                /* Approx +/- 2 semitones without floating-point pow() */
                Sint32 delta = (Sint32)((Sint64)c_inc * ch->bend / 65536);
                c_inc = (Uint32)((Sint32)c_inc + delta);
            }

            m_inc = (Uint32)(((Uint64)c_inc * p->mod_ratio_q8) >> 8);
            v->mod_phase += m_inc;
            v->carrier_phase += c_inc;

            mod_sig = s_sine_tab[(v->mod_phase >> PHASE_SHIFT) & SINE_TAB_MASK];
            /* Scale modulation index gently by envelope for richer attack */
            mod_sig = (mod_sig * (Sint32)p->mod_index_q8) >> 14;
            car_idx = ((v->carrier_phase >> PHASE_SHIFT) + (Uint32)mod_sig) & SINE_TAB_MASK;
            sample = s_sine_tab[car_idx];

            switch (v->env_stage) {
                case ENV_ATTACK:
                    v->env_level += p->attack_step;
                    if (v->env_level >= 65535) {
                        v->env_level = 65535;
                        v->env_stage = ENV_DECAY;
                    }
                    break;
                case ENV_DECAY:
                    v->env_level -= p->decay_step;
                    if (v->env_level <= (Sint32)p->sustain_level) {
                        v->env_level = (Sint32)p->sustain_level;
                        v->env_stage = ENV_SUSTAIN;
                    }
                    break;
                case ENV_SUSTAIN:
                    break;
                case ENV_RELEASE:
                default:
                    v->env_level -= p->release_step;
                    if (v->env_level <= 0) {
                        v->active = 0;
                        v->env_stage = ENV_OFF;
                        continue;
                    }
                    break;
            }
        }

        /* Combine envelope, note velocity, channel volume & expression */
        gain = (v->env_level >> 8); /* 0..255 */
        gain = (gain * (int)v->velocity) >> 7;
        gain = (gain * (int)ch->volume) >> 7;
        gain = (gain * (int)ch->expression) >> 7;

        acc += (sample * gain) >> 16; /* ~ +/- 127 per max voice */
    }

    /* Mix with conservative headroom alongside SFX channels */
    acc = (acc * s_master_vol) / 360;
    if (acc > 96)  acc = 96;
    if (acc < -96) acc = -96;
    return (int)acc;
}
