#pragma once

#include <cstddef>
#include <cstdint>

void matched_filter(const int16_t *in, int16_t *out, size_t total_samples);
