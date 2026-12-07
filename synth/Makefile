CC      ?= gcc
CFLAGS  ?= -O3 -march=native -Wall -Wextra -std=c11
LDFLAGS ?= -lm

OUT_DIR ?= output

.PHONY: all clean run-fm

all: melody_gen melody_gen_ranked melody_gen_fm

melody_gen: src/melody_gen.c
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

melody_gen_ranked: src/melody_gen_ranked.c
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

melody_gen_fm: src/melody_gen_fm.c
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

run-fm: melody_gen_fm
	./melody_gen_fm 10 $(OUT_DIR)

clean:
	rm -f melody_gen melody_gen_ranked melody_gen_fm
	rm -rf $(OUT_DIR) generated_midis ranked_midis ranked_fm_output
