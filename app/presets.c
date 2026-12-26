/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "instrument.h"
#include "fm_patch.h"
#include "drum808.h"
#include "sampledrum.h"
#include <string.h>

/* FM1 arrangements. Small musical recipes expand into the normal
 * editable project format, avoiding sixteen 4 KiB images in program Flash.
 * No random generation, engine allocation or live-state changes happen here.
 * Notes are MIDI pitches; masks read from bit 0 (the first sixteenth note).
 * Unused tracks stay empty, muted, and use the small PSG engine. */
enum { KEYS, BASS, ARP, LEAD, PAD, BEAT, PERC, STAB };
enum { SOFT_EP, ROUND_BASS, CLAV, SUB_BASS, TONES,
       /* Then DX7 programs 1..16, in goat_voices.inc order. */
       GOATS = TONES, BILLY = GOATS, NANNY, KID, OLD_BILLY, SCREAMER, FAINTER, CHOIR, MEH_KEYS,
       BLEAT_BASS, NECK_BELL, HOOVES, CUD, YODEL, ALPHORN, ROBOT, SHEEP };
struct part {
    uint8_t source : 3, role : 3;
    uint8_t tone, level, sends;
};
struct scene {
    char name[13];
    uint8_t bpm, root, minor, swing, rhythm, motif, count;
    uint8_t decay, delay_steps, feedback, fx_level;
    struct part part[5];
};
#define FM(tone, role, level, rev, dly) {GROOVE_DX7, role, tone, level, rev + 16*dly}
#define AC(tone, role, level, rev, dly) {GROOVE_303, role, tone, level, rev + 16*dly}
#define PS(tone, role, level, rev, dly) {GROOVE_PSG, role, tone, level, rev + 16*dly}
#define PL(tone, role, level, rev, dly) {GROOVE_PLUCK, role, tone, level, rev + 16*dly}
#define DR(level) {GROOVE_808, BEAT, 0, level, 0}
#define SA(role, level) {GROOVE_SAMPLE, role, 0, level, 1}
/* Sixteen genre sketches. Sends are intentional per part: bass stays
 * dry, keys get a small room, sparse leads and arps get tempo-related echoes.
 * delay_steps counts sixteenths at the scene's initial tempo. */
/* GOAT EDITION: beats use the 808 only, so songs sound the same whatever is
 * in the user sample bank. */
static const struct scene scenes[GROOVE_FACTORY_PROJECTS] = {
    {"GOAT PARADE", 104,45,1, 8,0,0,4, 64,2,34,76, {FM(MEH_KEYS,KEYS,112,4,1), FM(BLEAT_BASS,BASS,108,0,0), FM(NANNY,LEAD,104,3,2), DR(80)}},
    {"ACID GOAT",   130,38,1, 0,1,1,3, 38,2,42,68, {AC(1,BASS,42,0,1), DR(86), FM(SCREAMER,LEAD,84,2,4)}},
    {"MEH-LLOW",     82,41,1,18,2,2,4, 72,1,28,78, {FM(MEH_KEYS,KEYS,116,5,0), FM(SUB_BASS,BASS,92,0,0), DR(72), FM(KID,LEAD,92,4,3)}},
    {"ALPINE DAWN",  72,38,0, 0,0,3,3, 98,1,52,94, {FM(ALPHORN,LEAD,108,7,5), FM(NECK_BELL,ARP,84,7,4), FM(CHOIR,PAD,96,7,0)}},
    {"8-BIT BILLY", 142,36,0, 0,3,4,4, 40,2,24,66, {FM(ROBOT,LEAD,92,2,2), PS(1,BASS,80,0,0), DR(76), FM(HOOVES,ARP,100,2,1)}},
    {"BILLY GRUFF",  96,43,0, 5,4,5,4, 68,1,30,82, {PL(0,KEYS,105,5,1), FM(BILLY,LEAD,112,5,2), FM(HOOVES,ARP,104,3,0), FM(ROUND_BASS,BASS,87,0,0)}},
    {"NIGHT GRAZER",116,36,1, 0,1,0,4, 70,2,38,76, {FM(BLEAT_BASS,BASS,110,0,0), FM(CHOIR,PAD,92,5,0), FM(NANNY,ARP,84,2,3), DR(84)}},
    {"DUB PASTURE",  76,38,1,10,5,2,4, 74,1,70,84, {FM(SUB_BASS,BASS,99,0,0), FM(OLD_BILLY,STAB,96,4,6), DR(82), FM(KID,LEAD,90,3,5)}},
    {"HOOF FUNK",   112,40,1,12,6,5,4, 42,1,24,68, {FM(CLAV,STAB,97,2,0), FM(BLEAT_BASS,BASS,110,0,0), DR(83), FM(BILLY,LEAD,98,3,1)}},
    {"BELL HERD",    92,45,1, 0,3,3,4, 86,2,48,78, {FM(NECK_BELL,LEAD,100,5,4), FM(HOOVES,ARP,98,3,2), FM(SUB_BASS,BASS,82,0,0), FM(CHOIR,PAD,84,5,0)}},
    {"CLIFFHANGER", 108,38,1, 8,7,1,4, 62,2,35,76, {PL(2,LEAD,87,4,3), AC(3,BASS,37,0,0), DR(79), FM(FAINTER,PAD,100,4,2)}},
    {"CUD CHILL",    88,41,0,10,2,2,4, 62,1,27,76, {FM(SOFT_EP,KEYS,103,4,0), FM(ROUND_BASS,BASS,86,0,0), FM(CUD,LEAD,108,3,1), DR(66)}},
    {"BROKEN GATE", 134,36,1, 6,6,4,4, 46,2,42,70, {AC(2,BASS,38,0,1), FM(ROBOT,STAB,84,2,3), DR(84), FM(SCREAMER,LEAD,76,3,4)}},
    {"YODEL POP",   122,43,0, 0,0,5,5, 68,2,32,76, {FM(CHOIR,PAD,84,5,0), FM(BLEAT_BASS,BASS,106,0,0), FM(NECK_BELL,ARP,78,3,3), DR(84), FM(YODEL,LEAD,108,3,2)}},
    {"MINIMAL MEH", 124,45,1, 4,1,1,3, 46,2,45,72, {AC(1,BASS,39,0,1), DR(89), FM(MEH_KEYS,STAB,108,2,4)}},
    {"COUNT SHEEP",  68,36,0, 0,0,3,2, 90,1,42,80, {FM(SOFT_EP,KEYS,108,5,1), FM(SHEEP,LEAD,118,6,3)}}
};

#undef FM
#undef AC
#undef PS
#undef PL
#undef DR
#undef SA

/* Kick, backbeat, closed hat, open hat and a small percussion response. */
static const uint16_t beats[8][5] = {
    {0x0101,0x1010,0x5555,0x4000,0x0080},
    {0x1111,0x1010,0x4444,0x0400,0x8000},
    {0x0401,0x1010,0x4545,0x0000,0x8000},
    {0x0141,0x1010,0x5555,0x4000,0x0080},
    {0x0101,0x1010,0x0505,0x0000,0x4400},
    {0x0100,0x0100,0x5555,0x0000,0x4080},
    {0x0841,0x1010,0x5555,0x4000,0x0080},
    {0x0409,0x1010,0x4545,0x0400,0x2080}
};
static const uint16_t bass_masks[6] = {0x1525,0x6d6b,0x0501,0x1101,0x5555,0x4929};
static const int8_t melodies[6][16] = {
    {0,-1,2,-1,4,-1,2,1, 0,-1,4,-1,5,4,2,-1},
    {0,0,-1,4,0,-1,2,0, 5,-1,4,2,-1,0,2,-1},
    {-1,-1,2,-1,4,-1,-1,2, -1,1,-1,-1,0,-1,-1,-1},
    {4,-1,-1,-1,2,-1,1,-1, 0,-1,-1,2,5,-1,-1,-1},
    {0,2,4,5,4,-1,2,-1, 1,2,4,-1,5,4,2,-1},
    {-1,0,-1,2,-1,4,2,-1, 5,-1,4,2,-1,1,0,-1}
};
static unsigned bar_root(const struct scene *s, unsigned bar)
{
    static const uint8_t progression[4][4] = {{0,7,9,5},{0,8,3,10},{0,9,2,7},{0,5,8,7}};
    return s->root + progression[s->minor + 2*(s->motif & 1U)][bar];
}
static unsigned bar_minor(const struct scene *s, unsigned bar)
{
    static const uint8_t quality[4][4] = {{0,0,1,0},{1,0,0,0},{0,1,1,0},{1,1,0,0}};
    return quality[s->minor + 2*(s->motif & 1U)][bar];
}
static FM1_DSP_DATA const char fm_names[TONES][11] = {"SOFT EP   ","ROUND BASS","DRY CLAV  ","SUB BASS  "};
/* Three independently voiced operator pairs: body, colour and transient.
 * Unequal carrier levels avoid three identical full-level voices stacking. */
/* Pack recipe fields without changing the serialized patch layout. */
struct fm_pair { uint8_t level, coarse : 2, detune : 4, mod, ratio, fine, decay, body; };
_Static_assert(sizeof(struct part) == 4 && sizeof(struct fm_pair) == 7, "compact recipes");
struct fm_voice {
    uint8_t attack, decay, settle, release, body, sustain, mod_attack, mod_release, feedback;
    struct fm_pair pair[3];
};
static FM1_DSP_DATA const struct fm_voice voices[TONES] = {
    {94,49,28,60,86,0,96,64,0, {{98,1,7,44,1,0,60,35},{86,1,8,38,3,0,66,20},{72,2,6,31,1,0,72,0}}},
    {97,72,46,82,91,84,99,86,0, {{99,1,7,42,1,0,76,32},{74,2,7,32,1,0,82,20},{0,1,7,0,1,0,80,0}}},
    {99,75,47,80,42,0,99,83,1, {{96,1,7,67,1,0,82,18},{81,2,7,55,2,0,86,0},{0,1,7,0,1,0,80,0}}},
    {95,72,44,84,96,94,99,86,0, {{99,1,7,0,1,0,80,0},{0,1,7,0,1,0,80,0},{0,1,7,0,1,0,80,0}}}
};
static void demo_voice(uint8_t p[156], unsigned tone)
{
    const struct fm_voice *sound = &voices[tone];
    memset(p, 0, 156);
    memcpy(p + 145, fm_names[tone], 10);
    for (unsigned op = 0; op < 6; ++op) {
        uint8_t *v = p + 21 * op;
        const struct fm_pair *pair = &sound->pair[op / 2];
        unsigned carrier = op & 1U;
        v[0] = carrier ? sound->attack : sound->mod_attack;
        v[1] = carrier ? sound->decay : pair->decay;
        v[2] = sound->settle; v[3] = carrier ? sound->release : sound->mod_release;
        v[4] = 99; v[5] = carrier ? sound->body : pair->body;
        v[6] = carrier ? sound->sustain : sound->sustain ? pair->body : 0;
        v[8] = 50; v[10] = carrier ? 8 : 18; v[13] = 1;
        v[15] = carrier ? 2 : 4;
        v[16] = carrier ? pair->level : pair->mod;
        v[18] = carrier ? pair->coarse : pair->ratio;
        v[19] = carrier ? 0 : pair->fine; v[20] = pair->detune;
    }
    for (unsigned i = 126; i < 130; ++i) p[i] = 99;
    for (unsigned i = 130; i < 134; ++i) p[i] = 50;
    p[134] = 4; p[135] = sound->feedback;
    p[136] = 1; p[137] = 28; p[138] = 35; p[141] = 1; p[142] = 4;
    p[144] = 24; p[155] = 63;
}
static void preset(struct groove_preset *p, const struct part *v)
{
    p->type = v->source; p->volume = v->level; p->modified = 1;
    p->controls.envelope[2] = 100;
    if (v->source == GROOVE_DX7 && v->tone >= GOATS) {
        p->program = v->tone - GOATS; p->modified = 0;
        groove_fm_factory(p->data, p->program);
    }
    else if (v->source == GROOVE_DX7) {
        demo_voice(p->data, v->tone); p->program = v->tone; p->modified = 0;
    }
    else if (v->source == GROOVE_303) {
        static const uint8_t bass[4][BASS303_NPARAMS] = {
            {45,24,32,52,62,0,64,96,0,1,14,5},
            {60,66,73,56,74,0,64,94,6,1,26,10},
            {65,44,58,39,65,0,64,92,0,1,14,8},
            {34,18,20,62,42,1,64,100,0,1,20,5}
        };
        memcpy(p->data, bass[v->tone], BASS303_NPARAMS);
        p->program = p->data[BASS303_WAVE]; p->controls.mono = 1;
    } else if (v->source == GROOVE_808) {
        /* Public D8_PRESET_BYTES format: selectors, then two parameter sets.
         * Sound selectors must match each set for a lossless store/load. */
        unsigned at = D8_NUM;
        for (unsigned variant = 0; variant < 2; ++variant)
            for (unsigned part = 0; part <= D8_NUM; ++part)
                for (int i = 0; i < drum808_nparams((int)part); ++i) {
                    const fm1_param_t *d = drum808_param((int)part, i);
                    static const uint8_t levels[D8_NUM] = {70,52,46,42,38,36,46,28,25,30,29};
                    static const uint8_t pans[D8_NUM] = {64,64,49,64,79,54,72,80,47,77,72};
                    unsigned value = d->def;
                    if (!strcmp(d->name, "Sound")) value = variant;
                    if (part < D8_NUM) {
                        if (!strcmp(d->name, "Level")) value = levels[part];
                        else if (!strcmp(d->name, "Pan")) value = pans[part];
                        else if (!strcmp(d->name, "Rev")) value = part == D8_SD || part == D8_CP ? 24 : 9;
                        else if (!strcmp(d->name, "Dly")) value = part == D8_RS ? 12 : 0;
                        else if (!strcmp(d->name, "Decay") && part == D8_SD) value = 84;
                    }
                    p->data[at++] = (uint8_t)value;
                }
    } else if (v->source == GROOVE_SAMPLE) {
        p->sampler_pads = SAMPLE_DRUM_PADS;
        for (unsigned pad = 0; pad < SAMPLE_DRUM_PADS; ++pad) {
            uint8_t *pot = p->data + pad * SAMPLE_DRUM_PARAMS;
            for (unsigned i = 0; i < SAMPLE_DRUM_PARAMS; ++i) pot[i] = sampledrum_param(i)->def;
            static const uint8_t levels[SAMPLE_DRUM_PADS] = {105,83,75,83,72,73,58,62};
            pot[SAMPLE_DRUM_LEVEL] = levels[pad];
            pot[SAMPLE_DRUM_VELOCITY_LPF] = pad == 0 ? 12 : 30;
            if (pad == 6 || pad == 7) pot[SAMPLE_DRUM_CHOKE] = 1;
        }
    } else if (v->source == GROOVE_PLUCK) {
        static const uint8_t pluck[3][4] = {{88,70,24,48},{103,52,24,66},{79,89,24,42}};
        memcpy(p->data, pluck[v->tone], 4);
    } else {
        p->program = p->data[0] = v->tone; p->data[1] = 16;
        p->data[2] = 24; p->data[3] = v->role == BASS ? 20 : 38;
    }
    p->data[209] = v->sends;
}
const char *groove_factory_name(unsigned index)
{
    return index < GROOVE_FACTORY_PROJECTS ? scenes[index].name : NULL;
}
int groove_factory_build(unsigned index, struct groove_project *p)
{
    if (!p || index >= GROOVE_FACTORY_PROJECTS) return GROOVE_PROJECT_INVALID;
    const struct scene *s = &scenes[index];
    memset(p, 0, sizeof *p);
    memset(p->name, ' ', sizeof p->name); memcpy(p->name, s->name, strlen(s->name));
    p->tempo = s->bpm; p->mute = (uint8_t)(255U << s->count);
    unsigned delay = FM1_SAMPLE_RATE * 60U * s->delay_steps / (s->bpm * 32U);
    p->effects[0] = s->decay;
    p->effects[1] = (uint8_t)((delay - 166U + 7U) / 14U);
    p->effects[2] = s->feedback; p->effects[3] = s->fx_level;
    groove_sequence_defaults(&p->sequence); p->sequence.swing = s->swing;
    static const uint8_t open_chords[2][8] = {{4,4,11,14},{4,3,10,14}};
    memcpy(p->sequence.chord[12], open_chords, sizeof open_chords);
    groove_project_arp_defaults(p);
    for (unsigned t = 0; t < GROOVE_TRACKS; ++t) {
        const struct part empty = {GROOVE_PSG,LEAD,0,100,0};
        const struct part *v = t < s->count ? &s->part[t] : &empty;
        preset(&p->preset[t], v);
        if (t >= s->count) continue;
        for (unsigned bar = 0; bar < 4; ++bar) {
            unsigned root = bar_root(s, bar), minor = bar_minor(s, bar);
            for (unsigned i = 0; i < 16; ++i) {
                struct groove_step *n = &p->step[t][bar * 16 + i];
                unsigned bit = 1U << i, chord = 0, gate = 7, tie = 0, pitch = root + 24;
                if (v->role == BEAT || v->role == PERC) {
                    const uint16_t *b = beats[s->rhythm];
                    unsigned sample = v->source == GROOVE_SAMPLE;
                    if (v->role == BEAT && (b[0] & bit)) n->drums |= 1U;
                    if (b[1] & bit) n->drums |= (uint16_t)(1U << (v->role == PERC && sample ? 2 : 1));
                    if (b[2] & bit) n->drums |= (uint16_t)(1U << (sample ? 6 : 10));
                    if (b[3] & bit) {
                        n->drums &= (uint16_t)~(1U << (sample ? 6 : 10));
                        n->drums |= (uint16_t)(1U << (sample ? 7 : 9));
                    }
                    if ((b[4] & bit) && (bar & 1U)) n->drums |= (uint16_t)(1U << (sample ? 2 : 5));
                    if (bar == 3 && i == 15) n->drums |= (uint16_t)(1U << (sample ? 4 : 3));
                    if (n->drums) n->velocity = (uint8_t)((n->drums & 3U) ? 100 : i % 4 == 0 ? 74 : 59 + (bar & 1U)*4);
                    continue;
                }
                if (v->role == BASS) {
                    if (!(bass_masks[s->motif] & bit)) continue;
                    pitch = root + (i == 14 ? 12U : i == 7 || i == 11 ? 7U : 0U);
                    gate = 12;
                } else if (v->role == KEYS || v->role == PAD || v->role == STAB) {
                    unsigned mask = v->role == STAB ? 0x0444 : v->role == KEYS ? 0x0909 : 0x0001;
                    if (!(mask & bit)) continue;
                    pitch = root + 12; chord = minor ? 2 : 1;
                    if (v->role == KEYS && v->source == GROOVE_DX7) chord = 13U + minor;
                    if (v->role == PAD) { gate = 15; tie = 1; }
                    else if (v->role == KEYS) { gate = 12; tie = i == 0 || i == 8; }
                    else gate = 9;
                } else if (v->role == ARP) {
                    if (i & 1U) continue;
                    const unsigned offsets[4] = {0,minor ? 3U : 4U,7,12};
                    pitch = root + 24 + offsets[(i / 2 + bar) % 4];
                    gate = 9;
                } else {
                    int degree = melodies[s->motif][i];
                    if (degree < 0) continue;
                    static const uint8_t scale[2][7] = {{0,2,4,7,9,12,14},{0,3,5,7,10,12,15}};
                    pitch = root + 24 + scale[minor][degree]; gate = 11;
                }
                n->note = (uint8_t)pitch;
                n->velocity = (uint8_t)(i % 4 == 0 ? 100 : i % 2 == 0 ? 88 : 76);
                n->drums = (uint16_t)(chord | (gate << 5) | (tie << 12));
            }
        }
    }
    return groove_project_valid(p) ? 0 : GROOVE_PROJECT_INVALID;
}
