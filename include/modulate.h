#pragma once

#include <cstddef>
#include <cstdint>

void gen_bits(int *bits, size_t n);
void bpsk(const int *bits, int16_t *sym, size_t num_sym);
void qpsk(const int *bits, int16_t *sym, size_t num_sym);
void upsample(const int16_t *sym, size_t num_sym, int16_t *out, size_t sps);
void convolve(const int16_t *in, int16_t *out, size_t total_samples);
