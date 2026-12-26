/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* Offline goat inspection through the real simulator entry points.
 * goat_render OUTDIR [FIRST COUNT] -> one WAV per voice and per demo song, plus measurements.
 * Items 0..15 are voices and 16..31 songs, so ranges can run as parallel processes.
 * Exits nonzero if a goat is silent, clips, hangs after release or a song is invalid. */
#include "internal.h"
#include "fm_patch.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void sim_boot(unsigned clear);
const float *sim_render(void);
int sim_preset(unsigned slot);
int sim_factory_project(unsigned index);
enum { SR = 44100, MAX = SR * 40 };
static float pcm[MAX * 2];
static unsigned at, failures;
static void run(double seconds)
{
    unsigned end = at + (unsigned)(seconds * SR);
    while (at < end && at + FM1_BLOCK_FRAMES <= MAX) {
        memcpy(pcm + at * 2, sim_render(), FM1_BLOCK_FRAMES * 2 * sizeof(float));
        at += FM1_BLOCK_FRAMES;
    }
}
static void midi(unsigned a, unsigned b, unsigned c)
{ uint8_t m[3] = {(uint8_t)a, (uint8_t)b, (uint8_t)c}; fm1_midi_post(m, a >= 0xf0 ? 1 : (a & 0xe0) == 0xc0 ? 2 : 3); }
static void w32(FILE *f, unsigned v) { fwrite(&v, 4, 1, f); }
static void w16(FILE *f, unsigned v) { fwrite(&v, 2, 1, f); }
static void save(const char *dir, const char *name, float gain)
{
    char path[512]; snprintf(path, sizeof path, "%s/%s.wav", dir, name);
    for (char *c = path + strlen(dir) + 1; *c; ++c) if (*c == ' ') *c = '_';
    FILE *f = fopen(path, "wb"); if (!f) { perror(path); exit(2); }
    fwrite("RIFF", 4, 1, f); w32(f, 36 + at * 4); fwrite("WAVEfmt ", 8, 1, f); w32(f, 16);
    w16(f, 1); w16(f, 2); w32(f, SR); w32(f, SR * 4); w16(f, 4); w16(f, 16); fwrite("data", 4, 1, f); w32(f, at * 4);
    for (unsigned i = 0; i < at * 2; ++i) {
        float x = pcm[i] * gain; x = x > 1 ? 1 : x < -1 ? -1 : x;
        w16(f, (unsigned)(int)lrintf(x * 32767) & 0xffff);
    }
    fclose(f);
}
static float peak(unsigned a, unsigned b)
{ float p = 0; for (unsigned i = a * 2; i < b * 2; ++i) if (fabsf(pcm[i]) > p) p = fabsf(pcm[i]); return p; }
/* Rate and depth of the amplitude envelope: the strongest 3..16 Hz component. */
static void tremolo(unsigned a, unsigned n, double *rate, double *depth)
{
    enum { HOP = 128 }; static double env[4096]; unsigned m = n / HOP; double mean = 0;
    for (unsigned i = 0; i < m; ++i) {
        double s = 0; for (int k = -256; k < 384; ++k) { double x = pcm[(a + i * HOP + (unsigned)(k + 256)) * 2]; s += x * x; }
        env[i] = sqrt(s / 640); mean += env[i];
    }
    mean /= m; *rate = *depth = 0;
    for (double hz = 3; hz < 16; hz += .1) {
        double c = 0, s = 0;
        for (unsigned i = 0; i < m; ++i) { double w = .5 - .5 * cos(6.2831853 * i / m), p = 6.2831853 * hz * i * HOP / SR; c += w * (env[i] - mean) * cos(p); s += w * (env[i] - mean) * sin(p); }
        double d = 4 * sqrt(c * c + s * s) / m / (mean + 1e-9); if (d > *depth) { *depth = d; *rate = hz; }
    }
}
static double centroid(unsigned a)
{
    double num = 0, den = 0;
    for (unsigned k = 2; k < 600; ++k) {
        double c = 0, s = 0, hz = k * 15.0;
        for (unsigned i = 0; i < 8192; ++i) { double w = .5 - .5 * cos(6.2831853 * i / 8192), p = 6.2831853 * hz * i / SR; c += w * pcm[(a + i) * 2] * cos(p); s += w * pcm[(a + i) * 2] * sin(p); }
        double m = sqrt(c * c + s * s); num += m * hz; den += m;
    }
    return num / (den + 1e-12);
}
#define CHECK(c, what) do { if (!(c)) { printf("  FAIL %s: %s\n", name, what); ++failures; } } while (0)
int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    unsigned first = argc > 3 ? (unsigned)atoi(argv[2]) : 0, end = argc > 3 ? first + (unsigned)atoi(argv[3]) : 32;
    if (!first) printf("%-11s %6s %6s %6s %9s %7s\n", "voice", "peak", "trem", "depth", "centroid", "tail");
    for (unsigned v = 0; v < FM1_FM_GOATS; ++v) {
        if (v < first || v >= end) continue;
        uint8_t patch[156]; char name[16], file[32];
        groove_fm_factory(patch, v); memcpy(name, patch + 145, 10); name[10] = 0;
        sim_boot(1); at = 0; run(.1);
        midi(0xc0, v, 0); run(.05); at = 0;
        static const uint8_t keys[4] = {60, 55, 64, 72};
        for (unsigned i = 0; i < 4; ++i) { midi(0x90, keys[i], 110); run(i ? .8 : 1.6); midi(0x80, keys[i], 0); run(.35); }
        run(2);
        double rate, depth; tremolo(SR / 3, SR, &rate, &depth);
        float p = peak(0, at), tail = peak(at - SR / 10, at);
        printf("%-11s %6.3f %5.1fHz %5.0f%% %7.0fHz %7.4f\n", name, p, rate, depth * 100, centroid(SR / 3), tail);
        CHECK(p > .02f, "silent"); CHECK(p < .999f, "clips"); CHECK(tail < .002f, "hung note");
        snprintf(file, sizeof file, "voice_%02u_%s", v + 1, name);
        save(dir, file, .8f / (p + 1e-6f));
    }
    for (unsigned s = 0; s < GROOVE_FACTORY_PROJECTS; ++s) {
        if (s + 16 < first || s + 16 >= end) continue;
        const char *name = groove_factory_name(s); char file[40];
        sim_boot(1); at = 0;
        CHECK(!sim_factory_project(s), "does not build");
        CHECK(!groove_factory_load(s), "does not load");
        run(.05); at = 0; midi(0xfa, 0, 0); run(16); midi(0xfc, 0, 0); run(2.5);
        float p = peak(0, at), rms = 0; for (unsigned i = 0; i < SR * 32; ++i) rms += pcm[i] * pcm[i];
        printf("song %2u %-12s peak %.3f rms %.3f\n", s + 1, name, p, sqrtf(rms / (SR * 32)));
        CHECK(p > .05f, "silent"); CHECK(p < .999f, "clips");
        snprintf(file, sizeof file, "song_%02u_%s", s + 1, name); save(dir, file, 1);
    }
    if (failures) printf("BAA-D: %u failures\n", failures);
    return failures != 0;
}
