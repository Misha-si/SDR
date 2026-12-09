#include "modulate.h"
#include "config.h"

#include <stdlib.h>
#include <string.h>

void gen_bits(int *bits, size_t n){
    for (size_t i = 0; i < n; i++){
        bits[i] = rand() & 1;
    }
    
}

void bpsk(const int *bits, int16_t *sym, size_t num_sym){
    for (int i = 0; i < num_sym; i++){
        if (bits[i]==1){
            sym[2*i]=AMP;
        }  else {
            sym[2*i]=-AMP;
        }
        sym[2*i+1]=0;
    }
}

void qpsk(const int *bits, int16_t *sym, size_t num_sym){
    for (int i = 0; i< num_sym; i++){

        int bit_i = bits[2*i];
        int bit_q = bits[2*i+1];

        if (bit_i == 1){
            sym[2*i]=AMP;
        } else {
            sym[2*i]=-AMP;
        }

        if (bit_q == 1){
            sym[2*i+1]=AMP;
        } else {
            sym[2*i+1]=-AMP;
        }
    }
}

void upsample(const int16_t *sym, size_t num_sym, int16_t *out, size_t sps){
    memset(out, 0 , num_sym * sps *2*sizeof(int16_t));
    for (size_t i = 0;i < num_sym; i++){
        size_t idx = i*sps*2;
        out[idx] = sym[2*i];
        out[idx+1]= sym[2*i+1];
    }
}

void convolve(const int16_t *in, int16_t *out, size_t total_samples) {
    for (size_t n = 0; n < total_samples; n++) {
        int32_t sum_i = 0;
        int32_t sum_q = 0;

        for (size_t k = 0; k < SPS; k++) {
            if (n >= k) {
                size_t idx = n-k;
                sum_i += in[2*idx] * h[k];
                sum_q += in[2*idx + 1] * h[k];
            }
        }
        out[2*n] = (int16_t)sum_i;
        out[2*n+1] = (int16_t)sum_q;
    }
}
