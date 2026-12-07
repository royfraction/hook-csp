# Constrained Melody Generator in C

An algorithmic music generator in C that models catchy 4-bar melodies as a **Constraint Satisfaction Problem (CSP)** with **Depth-First Search (DFS) pruning**, **Shannon entropy filtering**, a **perceptual catchiness min-heap**, **Format 0 Standard MIDI (`.mid`) export**, and a zero-dependency **2-operator FM 16-bit PCM WAV synthesizer**.

## Why This Exists
Unconstrained pitch/rhythm enumeration explodes combinatorially. By enforcing stepwise motion (~70%+), controlled heroic leaps with gap-fill resolution, antecedent–consequent phrase symmetry, an interval/duration Shannon entropy band, and a fixed-capacity min-heap, the search stays fast and memory-bounded while surfacing memorable motifs.

## Build
```bash
make
