#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>

/* ============================================================================
 * Musical & Algorithmic Constants
 * ============================================================================ */
#define MAX_NOTES        16
#define HALF_BEATS       8      /* 2 bars of 4/4 measured in eighth-note units (4.0 beats = 8 eighths) */
#define TOTAL_BEATS      16     /* 4 bars of 4/4 measured in eighth-note units (8.0 beats = 16 eighths) */
#define N_DEGREES        11     /* 1.5 octaves of Major scale (degrees 0..10) */
#define PPQ              480    /* MIDI Ticks Per Quarter Note */
#define DEFAULT_TEMPO    500000 /* 120 BPM in microseconds per quarter note */

/* C Major scale MIDI pitches across 1.5 octaves (C4 to F5) */
static const uint8_t SCALE_MIDI[N_DEGREES] = {
    60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 77
};

/* Allowed durations in eighth-note units:
 * 1 = Eighth (0.5 beat), 2 = Quarter (1.0 beat), 3 = Dotted Quarter (1.5 beats), 4 = Half (2.0 beats) */
static const uint8_t DURATIONS[4] = {1, 2, 3, 4};
#define N_DURATIONS 4

/* Precomputed p * log2(p) table for fast Shannon Entropy on max 16 intervals */
static double ENTROPY_LUT[MAX_NOTES + 1][MAX_NOTES + 1];

static void init_entropy_lut(void) {
    for (int n = 1; n <= MAX_NOTES; n++) {
        for (int c = 0; c <= n; c++) {
            if (c == 0) {
                ENTROPY_LUT[n][c] = 0.0;
            } else {
                double p = (double)c / (double)n;
                ENTROPY_LUT[n][c] = -p * log2(p);
            }
        }
    }
}

/* ============================================================================
 * Standard MIDI File (Format 0) Serializer
 * ============================================================================ */
static void write_be32(FILE *f, uint32_t val) {
    uint8_t b[4] = {
        (uint8_t)((val >> 24) & 0xFF),
        (uint8_t)((val >> 16) & 0xFF),
        (uint8_t)((val >> 8)  & 0xFF),
        (uint8_t)(val & 0xFF)
    };
    fwrite(b, 1, 4, f);
}

static void write_be16(FILE *f, uint16_t val) {
    uint8_t b[2] = {
        (uint8_t)((val >> 8) & 0xFF),
        (uint8_t)(val & 0xFF)
    };
    fwrite(b, 1, 2, f);
}

/* Write Variable-Length Quantity (VLQ) for MIDI delta times */
static size_t encode_vlq(uint8_t *buf, uint32_t val) {
    uint8_t tmp[5];
    size_t count = 0;
    tmp[count++] = val & 0x7F;
    while ((val >>= 7) > 0) {
        tmp[count++] = (val & 0x7F) | 0x80;
    }
    for (size_t i = 0; i < count; i++) {
        buf[i] = tmp[count - 1 - i];
    }
    return count;
}

static bool export_midi(const char *filename, const uint8_t *degrees,
                        const uint8_t *durs_eighths, int note_count) {
    FILE *f = fopen(filename, "wb");
    if (!f) return false;

    /* 1. Write MThd Header Chunk (14 bytes total) */
    fwrite("MThd", 1, 4, f);
    write_be32(f, 6);        /* Header length */
    write_be16(f, 0);        /* Format 0 (single track) */
    write_be16(f, 1);        /* 1 track */
    write_be16(f, PPQ);      /* 480 ticks per quarter note */

    /* 2. Build Track Events in stack buffer */
    uint8_t track[1024];
    size_t pos = 0;

    /* Meta Event: Set Tempo (120 BPM = 500,000 us/quarter) at delta=0 */
    track[pos++] = 0x00;
    track[pos++] = 0xFF;
    track[pos++] = 0x51;
    track[pos++] = 0x03;
    track[pos++] = (DEFAULT_TEMPO >> 16) & 0xFF;
    track[pos++] = (DEFAULT_TEMPO >> 8)  & 0xFF;
    track[pos++] = DEFAULT_TEMPO & 0xFF;

    /* Program Change: Channel 0 -> Acoustic Grand Piano (0) */
    track[pos++] = 0x00;
    track[pos++] = 0xC0;
    track[pos++] = 0x00;

    /* Note On / Note Off pairs */
    for (int i = 0; i < note_count; i++) {
        uint8_t midi_pitch = SCALE_MIDI[degrees[i]];
        uint32_t ticks = (uint32_t)durs_eighths[i] * (PPQ / 2);

        /* Note On (delta = 0, velocity = 96) */
        pos += encode_vlq(&track[pos], 0);
        track[pos++] = 0x90;
        track[pos++] = midi_pitch;
        track[pos++] = 0x60;

        /* Note Off (delta = ticks, velocity = 0) */
        pos += encode_vlq(&track[pos], ticks);
        track[pos++] = 0x80;
        track[pos++] = midi_pitch;
        track[pos++] = 0x00;
    }

    /* Meta Event: End of Track */
    track[pos++] = 0x00;
    track[pos++] = 0xFF;
    track[pos++] = 0x2F;
    track[pos++] = 0x00;

    /* 3. Write MTrk Chunk */
    fwrite("MTrk", 1, 4, f);
    write_be32(f, (uint32_t)pos);
    fwrite(track, 1, pos, f);

    fclose(f);
    return true;
}

/* ============================================================================
 * High-Speed Constrained DFS Generator
 * ============================================================================ */
typedef struct {
    uint64_t nodes_visited;
    uint64_t melodies_found;
    uint64_t export_limit;
    const char *out_dir;
} SearchContext;

static inline bool is_heroic_leap(int abs_diff) {
    /* 4th (3 scale steps), 5th (4 scale steps), Octave (7 scale steps) */
    return (abs_diff == 3 || abs_diff == 4 || abs_diff == 7);
}

static inline bool is_open_cadence(uint8_t deg) {
    /* Supertonic (1 -> 2nd), Dominant (4 -> 5th), Leading Tone (6 -> 7th) */
    return (deg == 1 || deg == 4 || deg == 6);
}

static void evaluate_leaf(SearchContext *ctx, const uint8_t *pitches,
                          const uint8_t *durs, int len) {
    /* 1. Must resolve to Tonic (degree 0 = C4, degree 7 = C5) */
    if (pitches[len - 1] != 0 && pitches[len - 1] != 7) return;

    /* 2. Arch Contour Check: Global peak must lie strictly in the interior */
    uint8_t max_p = 0;
    int peak_idx = 0;
    for (int i = 0; i < len; i++) {
        if (pitches[i] > max_p) {
            max_p = pitches[i];
            peak_idx = i;
        }
    }
    if (peak_idx < 1 || peak_idx > len - 2) return;

    /* 3. Interval + Duration Joint Shannon Entropy */
    /* Map (interval in [-10..+10], dur in [1..4]) into 84 buckets */
    uint8_t hist[88] = {0};
    int transitions = len - 1;
    for (int i = 1; i < len; i++) {
        int interval = (int)pitches[i] - (int)pitches[i - 1] + 10; /* 0..20 */
        int bucket = interval * 4 + (durs[i] - 1);
        hist[bucket]++;
    }

    double entropy = 0.0;
    for (int b = 0; b < 84; b++) {
        if (hist[b] > 0) {
            entropy += ENTROPY_LUT[transitions][hist[b]];
        }
    }

    /* Goldilocks Complexity Band (bits per transition) */
    if (entropy < 2.1 || entropy > 3.1) return;

    ctx->melodies_found++;

    if (ctx->melodies_found <= ctx->export_limit) {
        char path[256];
        snprintf(path, sizeof(path), "%s/melody_%06llu.mid",
                 ctx->out_dir, (unsigned long long)ctx->melodies_found);
        export_midi(path, pitches, durs, len);
    }
}

/* Phase 2: Consequent Phrase (Bars 3-4) — mirrors antecedent rhythm & contour */
static void dfs_consequent(SearchContext *ctx, uint8_t *pitches, uint8_t *durs,
                           int ant_len, int idx, int leaps_used, int steps_count) {
    ctx->nodes_visited++;

    int total_len = ant_len * 2;
    if (idx == total_len) {
        if ((double)steps_count / (double)(total_len - 1) >= 0.70) {
            evaluate_leaf(ctx, pitches, durs, total_len);
        }
        return;
    }

    int mirror_idx = idx - ant_len;
    durs[idx] = durs[mirror_idx]; /* Lock rhythm to Antecedent */

    /* Final note resolves cleanly to Tonic (0 or 7) */
    if (idx == total_len - 1) {
        const uint8_t tonics[2] = {0, 7};
        for (int t = 0; t < 2; t++) {
            int diff = abs((int)tonics[t] - (int)pitches[idx - 1]);
            if (diff <= 2) {
                pitches[idx] = tonics[t];
                dfs_consequent(ctx, pitches, durs, ant_len, idx + 1,
                               leaps_used, steps_count + (diff <= 1 ? 1 : 0));
            }
        }
        return;
    }

    /* Echo Antecedent pitch with diatonic shift (-1, 0, +1) */
    for (int shift = -1; shift <= 1; shift++) {
        int cand = (int)pitches[mirror_idx] + shift;
        if (cand < 0 || cand >= N_DEGREES) continue;

        int abs_diff = abs(cand - (int)pitches[idx - 1]);
        int is_step = (abs_diff <= 1) ? 1 : 0;
        int is_leap = is_heroic_leap(abs_diff) ? 1 : 0;

        if (!is_step && !is_leap) continue;
        if (leaps_used + is_leap > 2) continue;

        pitches[idx] = (uint8_t)cand;
        dfs_consequent(ctx, pitches, durs, ant_len, idx + 1,
                       leaps_used + is_leap, steps_count + is_step);
    }
}

/* Phase 1: Antecedent Phrase (Bars 1-2, totaling HALF_BEATS = 8 eighth-note ticks) */
static void dfs_antecedent(SearchContext *ctx, uint8_t *pitches, uint8_t *durs,
                           int idx, int beats_used, int leaps_used, int steps_count) {
    ctx->nodes_visited++;

    if (beats_used == HALF_BEATS) {
        /* Halfway cadence must land on an open/tension degree (2, 5, or 7) */
        if (!is_open_cadence(pitches[idx - 1])) return;
        dfs_consequent(ctx, pitches, durs, idx, idx, leaps_used, steps_count);
        return;
    }

    if (idx >= MAX_NOTES / 2) return;

    uint8_t prev = pitches[idx - 1];
    int prev_interval = (idx >= 2) ? ((int)pitches[idx - 1] - (int)pitches[idx - 2]) : 0;

    for (int d_i = 0; d_i < N_DURATIONS; d_i++) {
        uint8_t dur = DURATIONS[d_i];
        if (beats_used + dur > HALF_BEATS) break; /* DURATIONS is sorted */

        /* Enforce strong-beat anchoring: dotted quarters/halves start on even eighth ticks */
        if (dur >= 3 && (beats_used % 2 != 0)) continue;

        for (int nxt = 0; nxt < N_DEGREES; nxt++) {
            int diff = nxt - (int)prev;
            int abs_diff = abs(diff);

            /* Gap-fill rule: a leap must be followed by a step in the opposite direction */
            if (is_heroic_leap(abs(prev_interval))) {
                if (!(abs_diff == 1 && (diff * prev_interval < 0))) {
                    continue;
                }
            }

            if (abs_diff <= 1) {
                pitches[idx] = (uint8_t)nxt;
                durs[idx] = dur;
                dfs_antecedent(ctx, pitches, durs, idx + 1, beats_used + dur,
                               leaps_used, steps_count + 1);
            } else if (is_heroic_leap(abs_diff) && leaps_used == 0) {
                pitches[idx] = (uint8_t)nxt;
                durs[idx] = dur;
                dfs_antecedent(ctx, pitches, durs, idx + 1, beats_used + dur,
                               leaps_used + 1, steps_count);
            }
        }
    }
}

int main(int argc, char **argv) {
    uint64_t export_limit = (argc > 1) ? strtoull(argv[1], NULL, 10) : 25;
    const char *out_dir = (argc > 2) ? argv[2] : "generated_midis";

#ifdef _WIN32
    mkdir(out_dir);
#else
    mkdir(out_dir, 0755);
#endif

    init_entropy_lut();

    SearchContext ctx = {
        .nodes_visited = 0,
        .melodies_found = 0,
        .export_limit = export_limit,
        .out_dir = out_dir
    };

    uint8_t pitches[MAX_NOTES];
    uint8_t durs[MAX_NOTES];

    /* Start on Tonic Triad degrees: 1 (C4), 3 (E4), 5 (G4), 8 (C5) */
    const uint8_t valid_starts[4] = {0, 2, 4, 7};

    for (int s = 0; s < 4; s++) {
        for (int d_i = 0; d_i < N_DURATIONS; d_i++) {
            pitches[0] = valid_starts[s];
            durs[0] = DURATIONS[d_i];
            dfs_antecedent(&ctx, pitches, durs, 1, durs[0], 0, 0);
        }
    }

    printf("Search Complete:\n");
    printf("  Nodes Visited   : %llu\n", (unsigned long long)ctx.nodes_visited);
    printf("  Valid Melodies  : %llu\n", (unsigned long long)ctx.melodies_found);
    printf("  MIDI Files Saved: %llu (in ./%s/)\n",
           (unsigned long long)(ctx.melodies_found < export_limit ? ctx.melodies_found : export_limit),
           out_dir);

    return 0;
}
