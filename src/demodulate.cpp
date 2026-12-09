#include "demodulate.h"
#include "config.h"

void matched_filter(const int16_t *in, int16_t *out, size_t total_samples) {
    for (size_t n = 0; n < total_samples; n++) {
        int32_t sum_i = 0;
        int32_t sum_q = 0;

        for (size_t k = 0; k < SPS; k++) {
            if (n >= k) {
                size_t idx = n - k;
                sum_i += in[2 * idx] * h[k];
                sum_q += in[2 * idx + 1] * h[k];
            }
        }
        out[2 * n]     = (int16_t)(sum_i / (int32_t)SPS);
        out[2 * n + 1] = (int16_t)(sum_q / (int32_t)SPS);
    }
}
