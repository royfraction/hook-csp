# Architecture & DSP Walkthrough

[← Back to README](../README.md)

This document traces the full execution pipeline of `melody_gen_fm.c`—from search-tree pruning and information-theoretic filtering down to binary MIDI and 16-bit PCM WAV serialization.

---

## 1. End-to-End Pipeline

1. **State Encoding:** Map diatonic scale degrees (`0..10`) and eighth-note ticks (`1..4`) onto stack-allocated `uint8_t` arrays.
2. **Antecedent DFS (`dfs_antecedent`):** Construct Bars 1–2 (`8` eighth-note ticks) under local intervallic, rhythmic, and cadence constraints.
3. **Consequent DFS (`dfs_consequent`):** Mirror the antecedent rhythm in Bars 3–4 while echoing the pitch contour ($\pm 1$ scale degree) and resolving to the tonic.
4. **Leaf Evaluation (`evaluate_leaf`):** Filter complete 4-bar phrases using stepwise ratio ($\ge 70\%$), interior arch contour, and a lookup-table Shannon entropy band (`2.1 – 3.1` bits).
5. **Catchiness Scoring & Min-Heap (`compute_catchiness_score`, `heap_consider`):** Score surviving melodies in `[0.0, 1.0]` and maintain only the top $N$ candidates in an $O(\log N)$ binary min-heap.
6. **Binary Export (`export_midi`, `export_wav_fm`):** Sort the top $N$ winners descending and write Format 0 Standard MIDI (`.mid`) and 44.1 kHz 2-operator FM WAV (`.wav`) files directly to disk.

---

## 2. State Space Representation

Rather than manipulating raw MIDI pitches (`60`–`77`) or floating-point beat timestamps, the engine encodes every note as two small integers:

* **Pitch Index (`0` to `10`):** An index into `SCALE_MIDI[]`, spanning $1.5$ octaves of the target scale. Operating in scale-degree indices guarantees every generated note is diatonically in-key and eliminates transposed duplicates.
* **Duration (`1` to `4`):** Measured in integer eighth-note ticks (`1` = eighth, `2` = quarter, `3` = dotted quarter, `4` = half). A 4/4 phrase of 4 bars equals $16$ eighth-note ticks, split into two 2-bar halves of `HALF_BEATS = 8` ticks each.

Because all candidate buffers (`uint8_t pitches[16]`, `uint8_t durs[16]`) live on the C call stack, the recursive search performs **zero heap allocations** inside the hot loop.

---

## 3. Two-Phase Depth-First Search

An unconstrained 16-note search across 11 pitches and 4 durations has $44^{16} \approx 1.9 \times 10^{26}$ states. The generator collapses this space using two coupled DFS phases:

### Phase 1: Antecedent (`dfs_antecedent` — Bars 1–2)
Builds the opening "question" phrase note-by-note while enforcing four $O(1)$ local rules per branch:

1. **Tonic Triad Opening:** `pitches[0]` must begin on scale degree $\hat{1}$, $\hat{3}$, $\hat{5}$, or $\hat{8}$ (`{0, 2, 4, 7}`) to anchor the tonal center immediately.
2. **Strong-Beat Alignment:** Longer durations (`dur >= 3`, dotted quarters and halves) are allowed only on even eighth-note ticks (`beats_used % 2 == 0`), preventing awkward syncopated ties across beat boundaries.
3. **Heroic Leap + Gap-Fill Law:** Transitions are restricted to unisons/steps (`abs_diff <= 1`) or a single "heroic leap" (`abs_diff` $\in \{3, 4, 7\}$, corresponding to a 4th, 5th, or octave). Whenever a leap occurs (`is_heroic_leap(abs(prev_interval))`), the very next note must step by `1` in the **opposite direction** (`diff * prev_interval < 0`).
4. **Open Halfway Cadence:** At `beats_used == HALF_BEATS` (8 ticks), the final note of Bar 2 must land on an unstable tension degree—supertonic ($\hat{2}$), dominant ($\hat{5}$), or leading tone ($\hat{7}$)—creating forward harmonic momentum.

### Phase 2: Consequent (`dfs_consequent` — Bars 3–4)
Once a valid antecedent of length `ant_len` completes, `dfs_consequent` generates the answering phrase:

* **Rhythmic Lock:** `durs[idx] = durs[idx - ant_len]` copies the exact rhythmic durations of Bars 1–2 for immediate structural familiarity.
* **Contour Echoing:** Each note echoes its antecedent counterpart shifted by `shift` $\in \{-1, 0, +1\}$ scale steps, except the final note (`idx == total_len - 1`), which resolves cleanly back to the tonic ($\hat{1}$ or $\hat{8}$).

---

## 4. Leaf Evaluation & Lookup-Table Shannon Entropy

When a full 4-bar phrase reaches a leaf node, `evaluate_leaf` applies three global filters:

1. **Stepwise Ratio ($\ge 70\%$):** At least $70\%$ of note-to-note transitions must be unisons or single scale steps (`steps_count / (total_len - 1) >= 0.70`).
2. **Interior Arch Contour:** The highest pitch (`max_p`) must sit strictly inside the phrase interior (`1 <= peak_idx <= len - 2`), rejecting melodies that climb monotonically to the end or drop flat from note one.
3. **Joint Interval-Duration Shannon Entropy:** Each transition `(pitch_delta, duration)` maps into one of $21 \times 4 = 84$ histogram buckets (`hist[88]`). Instead of calling `log2()` inside the search loop, the engine sums precomputed $-p \log_2 p$ values from `ENTROPY_LUT[transitions][count]`. Melodies outside `[2.1, 3.1]` bits are pruned.

---

## 5. Perceptual Catchiness Scoring & Top-$N$ Min-Heap

Surviving melodies are scored in `[0.0, 1.0]` by `compute_catchiness_score`:

$$\text{Score} = 0.35 \cdot S_{\text{metrical}} + 0.35 \cdot S_{\text{gap-fill}} + 0.30 \cdot S_{\text{symmetry}}$$

| Component | Weight | Definition |
| :--- | :--- | :--- |
| $S_{\text{metrical}}$ | `0.35` | Fraction of note onsets landing on quarter-note downbeats (even eighth-note ticks). |
| $S_{\text{gap-fill}}$ | `0.35` | Fraction of heroic leaps resolved immediately by a counter-step (`0.75` neutral baseline when zero leaps occur). |
| $S_{\text{symmetry}}$ | `0.30` | Fraction of consequent notes preserving the exact scale degree of their antecedent counterpart (`shift == 0`). |

To keep RAM usage minimal across millions of valid melodies, `heap_consider` maintains a fixed-capacity binary **min-heap** (`MinHeap`) of size $N$. Any candidate exceeding `heap.items[0].score` replaces the root and sifts down in $O(\log N)$ time. Once search completes, `qsort` sorts the $N$ winners descending by score.

---

## 6. Binary MIDI & 2-Operator FM WAV Serialization

For each top-$N$ winner, two zero-dependency binary serializers write output directly to disk:

### Format 0 Standard MIDI (`export_midi`)
* Writes a 14-byte big-endian `MThd` header (`Format 0`, `1` track, `PPQ = 480`).
* Emits meta-event `0xFF 0x51` for tempo (`120 BPM` = `500,000` $\mu\text{s}$/quarter) and program change `0xC0 0x00` (Acoustic Grand Piano).
* Encodes Variable-Length Quantity (VLQ) delta timestamps for paired `Note On` (`0x90`) and `Note Off` (`0x80`) messages inside `MTrk`.

### 2-Operator FM Synthesizer (`mix_fm_piano_note` & `export_wav_fm`)
Renders 44.1 kHz 16-bit mono PCM audio using phase modulation:

$$y[n] = A_{\text{car}}[n] \cdot \sin\!\Big(\phi_c[n] + I[n] \sin(\phi_m[n])\Big)$$

* **Harmonic Ratio (`1 : 2`):** Modulator phase $\phi_m$ runs at $2 \times f_c$ (one octave above carrier $f_c$), generating warm electric/acoustic piano overtones without metallic inharmonicity.
* **Dual Exponential Decay Envelopes:** Modulation index $I[n]$ decays rapidly ($\tau_{\text{mod}} = 0.16\text{ s}$) while carrier amplitude $A_{\text{car}}[n]$ decays slowly ($\tau_{\text{car}} = 0.85\text{ s}$), simulating a hammer strike whose initial brightness settles into a pure fundamental sustain.
* **Anti-Click Ramp & Soft Clipping:** Applies a 4 ms linear attack ramp, a quadratic damper release over `TAIL_SECONDS` (`0.35 s`), `tanh()` soft-clipping, and a standard 44-byte RIFF/WAVE header.
