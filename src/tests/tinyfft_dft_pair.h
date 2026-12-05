/*
 * (c) 2026, Roberto A. Foglietta <roberto.foglietta@gmail.com>, GPLv2
 */

#ifndef STS_TINYFFT_DFT_PAIR_H
#define STS_TINYFFT_DFT_PAIR_H

#ifndef _USE_TINY_FFT
#error "tinyfft DFT helper requires -D_USE_TINY_FFT"
#endif

#include <stddef.h>
#include <stdint.h>

struct tinyfft_dft_pair_plan;
struct tinyfft_dft_pair_workspace;

/*
 * A plan owns the immutable twiddle-factor table and may be shared by all
 * worker threads. A workspace is private to one worker thread.
 *
 * n must be a power of two supported by tinyfft (2 <= n <= INT_MAX).
 */
struct tinyfft_dft_pair_plan *tinyfft_dft_pair_plan_create(size_t n);
void tinyfft_dft_pair_plan_destroy(struct tinyfft_dft_pair_plan *plan);

struct tinyfft_dft_pair_workspace *
tinyfft_dft_pair_workspace_create(const struct tinyfft_dft_pair_plan *plan);
void tinyfft_dft_pair_workspace_destroy(struct tinyfft_dft_pair_workspace *ws);

/*
 * Compute the two NIST DFT-test N1 counts with one complex FFT.
 *
 * bits_a and bits_b contain one byte per bit (0 or 1). If bits_b is NULL,
 * the transform is formed as x + i*x and only n1_a should be recorded; this
 * is used for an odd final stream.
 *
 * tinyfft's bit-reversed output is consumed directly. The NIST DFT test only
 * counts magnitudes in bins [0, n/2), so no spectrum permutation is needed.
 *
 * Returns 0 on success, otherwise a positive errno value.
 */
int tinyfft_dft_pair_count(const struct tinyfft_dft_pair_plan *plan,
                           struct tinyfft_dft_pair_workspace *ws,
                           const uint8_t *bits_a,
                           const uint8_t *bits_b,
                           double threshold_squared,
                           long *n1_a,
                           long *n1_b);

#endif
