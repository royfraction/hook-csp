# 🎵 hook-csp

[![C11](https://img.shields.io/badge/standard-C11-blue.svg)](https://en.cppreference.com/w/c/11)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![CI](https://img.shields.io/badge/build-passing-brightgreen.svg)](#)

**Brute-forcing catchiness in pure C.**

Ever wondered why *"Twinkle, Twinkle, Little Star"*, *"Ode to Joy"*, and *"Star Wars"* get stuck in your head while random notes sound like a cat walking across a piano? Iconic melodies aren't random—they follow hidden mathematical and cognitive rules.

This zero-dependency C engine exhaustively searches millions of musical combinations, prunes away the boring or chaotic ones, ranks the survivors by "catchiness," and exports them as both **MIDI (`.mid`)** and **16-bit FM electric-piano audio (`.wav`)**—no external synth libraries required.

---

## 🧠 How It Works (The Secret Sauce)

Instead of generating $10^{24}$ random note sequences, the search tree uses **Constraint Satisfaction (DFS + Branch-and-Bound)** to keep only melodies with real hit-song DNA:

1. **70%+ Stepwise Motion:** Memorable tunes mostly walk up and down adjacent notes so humans can easily hum them.
2. **One "Heroic Leap" + Gap-Fill:** Every great hook jumps (a 4th, 5th, or octave) and immediately steps back in the opposite direction to resolve the tension.
3. **Call-and-Response Symmetry:** Bars 1–2 ask a musical question (ending on an unresolved note); Bars 3–4 echo the rhythm and resolve cleanly back home to the tonic.
4. **Goldilocks Shannon Entropy:** Filters out tunes that are too repetitive (boring) or too unpredictable (random noise), keeping only melodies in the sweet spot (`2.1 – 3.1` bits).
5. **Top-N Min-Heap & Built-in FM Synth:** Scores every valid melody for rhythmic stability and symmetry, keeps only the top $N$ in a tiny min-heap, and synthesizes ready-to-play `.wav` files straight from C.

---


## ⚡ Quick Start

### 1. Build
Requires only `gcc` (or `clang`) and `make`:
```bash
make
```

### 2. Generate & Listen
Generate the top 5 catchiest melodies and export .mid + .wav files into ./output/:

```bash
./melody_gen_fm 5 output
```
Example terminal output:
```
Search Complete:
  Nodes Visited  : 482916
  Valid Melodies : 18420
  Exporting Top 5 (.mid + .wav) to ./output/:
  #01 | score=0.9125 | output/top_001_score_0.913.mid + output/top_001_score_0.913.wav
  #02 | score=0.8958 | output/top_002_score_0.896.mid + output/top_002_score_0.896.wav
  #03 | score=0.8875 | output/top_003_score_0.888.mid + output/top_003_score_0.888.wav
  #04 | score=0.8792 | output/top_004_score_0.879.mid + output/top_004_score_0.879.wav
  #05 | score=0.8750 | output/top_005_score_0.875.mid + output/top_005_score_0.875.wav
```
Play them immediately with any audio player (mpv, ffplay, VLC, or Windows Media Player):
```
mpv output/*.wav
```

## 📦 What's Included

| Binary | What It Does |
| --- | --- |
| `melody_gen` | Streams constrained 4-bar melodies straight to `.mid` files. |
| `melody_gen_ranked` | Adds perceptual catchiness scoring and keeps the top $N$ via a min-heap. |
| `melody_gen_fm` | Everything above + a built-in **2-operator FM synthesizer** that renders `.wav` audio directly. |

## 🎛️ Customize the Vibe

Want a different mood? Open `src/melody_gen_fm.c` and swap `SCALE_MIDI`:

* **Major (Default):** `{60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 77}` — bright and anthemic
* **Major Pentatonic:** `{60, 62, 64, 67, 69, 72, 74, 76}` — pure folk/pop hook machine
* **Natural Minor:** `{60, 62, 63, 65, 67, 68, 70, 72, 74, 75, 77}` — dramatic and cinematic

## 🤝 Contributing

Pull requests and experiments are welcome! Whether you want to tune the catchiness weights, add new scales or chord constraints, improve the FM synth patch, or optimize the DFS pruning pass:

1. Fork the repo and create a feature branch.
2. Compile with `-Wall -Wextra` to make sure warnings stay at zero.
3. Open a PR with a brief note on what changed (and include a sample `.wav` / `.mid` or score comparison if you tweaked the scoring or synthesis).

## 📄 License
MIT — fork it, remix the synth, and go write a chart-topper

