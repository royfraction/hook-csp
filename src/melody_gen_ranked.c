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
#define HALF_BEATS       8      /* 2 bars of 4/4 in eighth-note units */
#define N_DEGREES        11     /* 1.5 octaves of Major scale (0..10) */
#define PPQ              480    /* MIDI Ticks Per Quarter Note */
#define DEFAULT_TEMPO    500000 /* 120 BPM */

static const uint8_t SCALE_MIDI[N_DEGREES] = {
    60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 77
};

/* Durations in eighth-note units: 1=Eighth, 2=Quarter, 3=Dotted Quarter, 4=Half */
static const uint8_t DURATIONS[4] = {1, 2, 3, 4};
#define N_DURATIONS 4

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
 * Top-N Min-Heap Data Structure
 * ============================================================================ */
typedef struct {
    double  score;
    int     note_count;
    uint8_t pitches[MAX_NOTES];
    uint8_t durs[MAX_NOTES];
} TopMelody;

typedef struct {
    TopMelody *items;
    size_t     size;
    size_t     capacity;
} MinHeap;

static void heap_swap(TopMelody *a, TopMelody *b) {
    TopMelody tmp = *a;
    *a = *b;
    *b = tmp;
}

static void sift_down(MinHeap *h, size_t idx) {
    while (true) {
        size_t left = 2 * idx + 1;
        size_t right = 2 * idx + 2;
        size_t smallest = idx;

        if (left < h->size && h->items[left].score < h->items[smallest].score) {
            smallest = left;
        }
        if (right < h->size && h->items[right].score < h->items[smallest].score) {
            smallest = right;
        }
        if (smallest == idx) break;

        heap_swap(&h->items[idx], &h->items[smallest]);
        idx = smallest;
    }
}

static void sift_up(MinHeap *h, size_t idx) {
    while (idx > 0) {
        size_t parent = (idx - 1) / 2;
        if (h->items[idx].score >= h->items[parent].score) break;
        heap_swap(&h->items[idx], &h->items[parent]);
        idx = parent;
    }
}

static void heap_consider(MinHeap *h, double score, const uint8_t *pitches,
                          const uint8_t *durs, int len) {
    if (h->capacity == 0) return;

    if (h->size < h->capacity) {
        size_t idx = h->size++;
        h->items[idx].score = score;
        h->items[idx].note_count = len;
        memcpy(h->items[idx].pitches, pitches, (size_t)len);
        memcpy(h->items[idx].durs, durs, (size_t)len);
        sift_up(h, idx);
    } else if (score > h->items[0].score) {
        h->items[0].score = score;
        h->items[0].note_count = len;
        memcpy(h->items[0].pitches, pitches, (size_t)len);
        memcpy(h->items[0].durs, durs, (size_t)len);
        sift_down(h, 0);
    }
}

static int cmp_melody_desc(const void *a, const void *b) {
    const TopMelody *ma = (const TopMelody *)a;
    const TopMelody *mb = (const TopMelody *)b;
    if (mb->score > ma->score) return 1;
    if (mb->score < ma->score) return -1;
    return 0;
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

    fwrite("MThd", 1, 4, f);
    write_be32(f, 6);
    write_be16(f, 0);
    write_be16(f, 1);
    write_be16(f, PPQ);

    uint8_t track[1024];
    size_t pos = 0;

    /* Tempo: 120 BPM */
    track[pos++] = 0x00;
    track[pos++] = 0xFF;
    track[pos++] = 0x51;
    track[pos++] = 0x03;
    track[pos++] = (DEFAULT_TEMPO >> 16) & 0xFF;
    track[pos++] = (DEFAULT_TEMPO >> 8)  & 0xFF;
    track[pos++] = DEFAULT_TEMPO & 0xFF;

    /* Acoustic Grand Piano */
    track[pos++] = 0x00;
    track[pos++] = 0xC0;
    track[pos++] = 0x00;

    for (int i = 0; i < note_count; i++) {
        uint8_t midi_pitch = SCALE_MIDI[degrees[i]];
        uint32_t ticks = (uint32_t)durs_eighths[i] * (PPQ / 2);

        pos += encode_vlq(&track[pos], 0);
        track[pos++] = 0x90;
        track[pos++] = midi_pitch;
        track[pos++] = 0x60;

        pos += encode_vlq(&track[pos], ticks);
        track[pos++] = 0x80;
        track[pos++] = midi_pitch;
        track[pos++] = 0x00;
    }

    track[pos++] = 0x00;
    track[pos++] = 0xFF;
    track[pos++] = 0x2F;
    track[pos++] = 0x00;

    fwrite("MTrk", 1, 4, f);
    write_be32(f, (uint32_t)pos);
    fwrite(track, 1, pos, f);

    fclose(f);
    return true;
}

/* ============================================================================
 * Perceptual Catchiness Scoring & Constrained DFS
 * ============================================================================ */
typedef struct {
    uint64_t nodes_visited;
    uint64_t melodies_found;
    MinHeap  top_heap;
} SearchContext;

static inline bool is_heroic_leap(int abs_diff) {
    return (abs_diff == 3 || abs_diff == 4 || abs_diff == 7);
}

static inline bool is_open_cadence(uint8_t deg) {
    return (deg == 1 || deg == 4 || deg == 6);
}

/* Computes perceptual catchiness in [0.0 .. 1.0]:
 * 0.35 * metrical_stability + 0.35 * gap_fill_ratio + 0.30 * motivic_symmetry */
static double compute_catchiness_score(const uint8_t *pitches, const uint8_t *durs,
                                       int len, int ant_len) {
    /* 1. Metrical stability: fraction of notes starting on quarter-note beats (even eighth tick) */
    int tick = 0;
    int strong_onsets = 0;
    for (int i = 0; i < len; i++) {
        if ((tick % 2) == 0) {
            strong_onsets++;
        }
        tick += durs[i];
    }
    double metrical_stability = (double)strong_onsets / (double)len;

    /* 2. Gap-fill resolution: leaps followed by a single step in opposite direction */
    int total_leaps = 0;
    int resolved_leaps = 0;
    for (int i = 1; i < len - 1; i++) {
        int prev_diff = (int)pitches[i] - (int)pitches[i - 1];
        if (is_heroic_leap(abs(prev_diff))) {
            total_leaps++;
            int next_diff = (int)pitches[i + 1] - (int)pitches[i];
            if (abs(next_diff) == 1 && (next_diff * prev_diff < 0)) {
                resolved_leaps++;
            }
        }
    }
    double gap_fill_ratio = (total_leaps == 0)
        ? 0.75 /* Neutral baseline if no leaps occurred */
        : (double)resolved_leaps / (double)total_leaps;

    /* 3. Motivic symmetry: exact pitch echo across antecedent -> consequent */
    int cons_notes = len - ant_len;
    int exact_echoes = 0;
    for (int i = ant_len; i < len; i++) {
        if (pitches[i] == pitches[i - ant_len]) {
            exact_echoes++;
        }
    }
    double motivic_symmetry = (cons_notes > 0)
        ? (double)exact_echoes / (double)cons_notes
        : 0.0;

    return (0.35 * metrical_stability) +
           (0.35 * gap_fill_ratio) +
           (0.30 * motivic_symmetry);
}

static void evaluate_leaf(SearchContext *ctx, const uint8_t *pitches,
                          const uint8_t *durs, int len, int ant_len) {
    if (pitches[len - 1] != 0 && pitches[len - 1] != 7) return;

    uint8_t max_p = 0;
    int peak_idx = 0;
    for (int i = 0; i < len; i++) {
        if (pitches[i] > max_p) {
            max_p = pitches[i];
            peak_idx = i;
        }
    }
    if (peak_idx < 1 || peak_idx > len - 2) return;

    uint8_t hist[88] = {0};
    int transitions = len - 1;
    for (int i = 1; i < len; i++) {
        int interval = (int)pitches[i] - (int)pitches[i - 1] + 10;
        int bucket = interval * 4 + (durs[i] - 1);
        hist[bucket]++;
    }

    double entropy = 0.0;
    for (int b = 0; b < 84; b++) {
        if (hist[b] > 0) {
            entropy += ENTROPY_LUT[transitions][hist[b]];
        }
    }

    if (entropy < 2.1 || entropy > 3.1) return;

    ctx->melodies_found++;
    double score = compute_catchiness_score(pitches, durs, len, ant_len);
    heap_consider(&ctx->top_heap, score, pitches, durs, len);
}

static void dfs_consequent(SearchContext *ctx, uint8_t *pitches, uint8_t *durs,
                           int ant_len, int idx, int leaps_used, int steps_count) {
    ctx->nodes_visited++;

    int total_len = ant_len * 2;
    if (idx == total_len) {
        if ((double)steps_count / (double)(total_len - 1) >= 0.70) {
            evaluate_leaf(ctx, pitches, durs, total_len, ant_len);
        }
        return;
    }

    int mirror_idx = idx - ant_len;
    durs[idx] = durs[mirror_idx];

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

static void dfs_antecedent(SearchContext *ctx, uint8_t *pitches, uint8_t *durs,
                           int idx, int beats_used, int leaps_used, int steps_count) {
    ctx->nodes_visited++;

    if (beats_used == HALF_BEATS) {
        if (!is_open_cadence(pitches[idx - 1])) return;
        dfs_consequent(ctx, pitches, durs, idx, idx, leaps_used, steps_count);
        return;
    }

    if (idx >= MAX_NOTES / 2) return;

    uint8_t prev = pitches[idx - 1];
    int prev_interval = (idx >= 2) ? ((int)pitches[idx - 1] - (int)pitches[idx - 2]) : 0;

    for (int d_i = 0; d_i < N_DURATIONS; d_i++) {
        uint8_t dur = DURATIONS[d_i];
        if (beats_used + dur > HALF_BEATS) break;
        if (dur >= 3 && (beats_used % 2 != 0)) continue;

        for (int nxt = 0; nxt < N_DEGREES; nxt++) {
            int diff = nxt - (int)prev;
            int abs_diff = abs(diff);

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
    size_t top_n = (argc > 1) ? (size_t)strtoull(argv[1], NULL, 10) : 10;
    const char *out_dir = (argc > 2) ? argv[2] : "top_midis";

#ifdef _WIN32
    mkdir(out_dir);
#else
    mkdir(out_dir, 0755);
#endif

    init_entropy_lut();

    TopMelody *heap_buf = (TopMelody *)calloc(top_n > 0 ? top_n : 1, sizeof(TopMelody));
    if (!heap_buf) {
        perror("Failed to allocate min-heap");
        return 1;
    }

    SearchContext ctx = {
        .nodes_visited = 0,
        .melodies_found = 0,
        .top_heap = {
            .items = heap_buf,
            .size = 0,
            .capacity = top_n
        }
    };

    uint8_t pitches[MAX_NOTES];
    uint8_t durs[MAX_NOTES];
    const uint8_t valid_starts[4] = {0, 2, 4, 7};

    for (int s = 0; s < 4; s++) {
        for (int d_i = 0; d_i < N_DURATIONS; d_i++) {
            pitches[0] = valid_starts[s];
            durs[0] = DURATIONS[d_i];
            dfs_antecedent(&ctx, pitches, durs, 1, durs[0], 0, 0);
        }
    }

    /* Sort collected top-N melodies from highest to lowest catchiness score */
    qsort(ctx.top_heap.items, ctx.top_heap.size, sizeof(TopMelody), cmp_melody_desc);

    printf("Search Complete:\n");
    printf("  Nodes Visited   : %llu\n", (unsigned long long)ctx.nodes_visited);
    printf("  Valid Melodies  : %llu\n", (unsigned long long)ctx.melodies_found);
    printf("  Exporting Top %zu to ./%s/:\n", ctx.top_heap.size, out_dir);

    for (size_t i = 0; i < ctx.top_heap.size; i++) {
        const TopMelody *m = &ctx.top_heap.items[i];
        char path[256];
        snprintf(path, sizeof(path), "%s/top_%03zu_score_%.3f.mid",
                 out_dir, i + 1, m->score);
        export_midi(path, m->pitches, m->durs, m->note_count);
        printf("  #%02zu | score=%.4f | notes=%d\n", i + 1, m->score, m->note_count);
    }

    free(heap_buf);
    return 0;
}
