/*
 * (c) 2026, Roberto A. Foglietta <roberto.foglietta@gmail.com>, GPLv2
 */

#ifndef TINYFFT_DFT_PAIR_H
#define TINYFFT_DFT_PAIR_H

#include <complex.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Run one tinyfft AVX complex transform carrying two independent real
 * NIST DFT-test sequences, then count the below-threshold bins for each.
 *
 * Preconditions:
 *   - n == 2^k, with 1 <= k <= 30
 *   - bits_a and bits_b each contain n bytes, each byte is 0 or 1
 *   - xr and xi each contain n doubles and are 32-byte aligned
 *   - w contains n/2 complex twiddle factors initialized by tfft_init_avx(k,w)
 *   - threshold is sqrt(log(20) * n), as used by the NIST DFT test
 *
 * Returns 0 on success, or a positive errno value on failure.
 */
int tinyfft_dft_pair_count_avx(unsigned int k, size_t n,
                              const uint8_t *bits_a,
                              const uint8_t *bits_b,
                              double *xr, double *xi,
                              const double complex *w,
                              double threshold,
                              long *n1_a, long *n1_b);

#endif
