/*
 * (c) 2026, Roberto A. Foglietta <roberto.foglietta@gmail.com>, GPLv2
 */

#define _POSIX_C_SOURCE 200112L

#ifndef _USE_TINY_FFT
#error "Test 16 requires -D_USE_TINY_FFT"
#endif

#include "tinyfft_dft_pair.h"

#include <complex.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

#ifdef TINYFFT_USE_AVX
#include "tinyfft_avx.h"
#else
#include "tinyfft.h"
#endif

struct tinyfft_dft_pair_plan {
    size_t n;
    int k;
    double complex *w;
};

struct tinyfft_dft_pair_workspace {
#ifdef TINYFFT_USE_AVX
    double *xr;
    double *xi;
#else
    double complex *z;
#endif
};

static int
is_power_of_two(size_t n)
{
    return n >= 2 && (n & (n - 1)) == 0;
}

static void *
alloc_aligned_32(size_t bytes)
{
    void *ptr = NULL;
    int rc;

    rc = posix_memalign(&ptr, 32, bytes);
    if (rc != 0) {
        errno = rc;
        return NULL;
    }
    return ptr;
}

struct tinyfft_dft_pair_plan *
tinyfft_dft_pair_plan_create(size_t n)
{
    struct tinyfft_dft_pair_plan *plan;
    size_t p;
    size_t twiddle_count;
    int k = 0;

    if (!is_power_of_two(n) || n > (size_t)INT_MAX) {
        errno = EINVAL;
        return NULL;
    }

    for (p = n; p > 1; p >>= 1)
        ++k;

    plan = calloc(1, sizeof(*plan));
    if (plan == NULL)
        return NULL;

    twiddle_count = n / 2;
    if (twiddle_count > SIZE_MAX / sizeof(plan->w[0])) {
        free(plan);
        errno = EOVERFLOW;
        return NULL;
    }
    plan->w = alloc_aligned_32(twiddle_count * sizeof(plan->w[0]));
    if (plan->w == NULL) {
        free(plan);
        return NULL;
    }

    plan->n = n;
    plan->k = k;
#ifdef TINYFFT_USE_AVX
    tfft_init_avx(plan->k, plan->w);
#else
    tfft_init(plan->k, plan->w);
#endif
    return plan;
}

void
tinyfft_dft_pair_plan_destroy(struct tinyfft_dft_pair_plan *plan)
{
    if (plan == NULL)
        return;
    free(plan->w);
    free(plan);
}

struct tinyfft_dft_pair_workspace *
tinyfft_dft_pair_workspace_create(const struct tinyfft_dft_pair_plan *plan)
{
    struct tinyfft_dft_pair_workspace *ws;
    size_t bytes;

    if (plan == NULL) {
        errno = EINVAL;
        return NULL;
    }

    ws = calloc(1, sizeof(*ws));
    if (ws == NULL)
        return NULL;

#ifdef TINYFFT_USE_AVX
    if (plan->n > SIZE_MAX / sizeof(double)) {
        free(ws);
        errno = EOVERFLOW;
        return NULL;
    }
    bytes = plan->n * sizeof(double);
    ws->xr = alloc_aligned_32(bytes);
    ws->xi = alloc_aligned_32(bytes);
    if (ws->xr == NULL || ws->xi == NULL) {
        free(ws->xr);
        free(ws->xi);
        free(ws);
        return NULL;
    }
#else
    if (plan->n > SIZE_MAX / sizeof(*ws->z)) {
        free(ws);
        errno = EOVERFLOW;
        return NULL;
    }
    bytes = plan->n * sizeof(*ws->z);
    ws->z = malloc(bytes);
    if (ws->z == NULL) {
        free(ws);
        return NULL;
    }
#endif
    return ws;
}

void
tinyfft_dft_pair_workspace_destroy(struct tinyfft_dft_pair_workspace *ws)
{
    if (ws == NULL)
        return;
#ifdef TINYFFT_USE_AVX
    free(ws->xr);
    free(ws->xi);
#else
    free(ws->z);
#endif
    free(ws);
}

int
tinyfft_dft_pair_count(const struct tinyfft_dft_pair_plan *plan,
                       struct tinyfft_dft_pair_workspace *ws,
                       const uint8_t *bits_a,
                       const uint8_t *bits_b,
                       double threshold_squared,
                       long *n1_a,
                       long *n1_b)
{
    size_t i;
    size_t p;
    size_t q;
    size_t bit;
    size_t half;
    size_t n;
    double ar;
    double ai;
    double br;
    double bi;
    double zr;
    double zi;
    double nr;
    double ni;

    if (plan == NULL || ws == NULL || bits_a == NULL || n1_a == NULL ||
        n1_b == NULL || !isfinite(threshold_squared) ||
        threshold_squared <= 0.0)
        return EINVAL;

    n = plan->n;
    for (i = 0; i < n; ++i) {
        uint8_t a = bits_a[i];
        uint8_t b = bits_b != NULL ? bits_b[i] : a;

        if (a > 1 || b > 1)
            return EINVAL;
#ifdef TINYFFT_USE_AVX
        ws->xr[i] = a ? 1.0 : -1.0;
        ws->xi[i] = b ? 1.0 : -1.0;
#else
        ws->z[i] = (a ? 1.0 : -1.0) + I * (b ? 1.0 : -1.0);
#endif
    }

#ifdef TINYFFT_USE_AVX
    tfft_fft_avx(plan->k, ws->xr, ws->xi, plan->w);
#else
    tfft_fft(plan->k, ws->z, plan->w);
#endif

#ifdef TINYFFT_USE_AVX
#define TFFT_RE(i) (ws->xr[(i)])
#define TFFT_IM(i) (ws->xi[(i)])
#else
#define TFFT_RE(i) (creal(ws->z[(i)]))
#define TFFT_IM(i) (cimag(ws->z[(i)]))
#endif

    half = n >> 1;
    *n1_a = (TFFT_RE(0) * TFFT_RE(0) < threshold_squared) ? 1 : 0;
    *n1_b = (TFFT_IM(0) * TFFT_IM(0) < threshold_squared) ? 1 : 0;

    /*
     * Natural bins k=1..n/2-1 are stored at p=bitrev(k), which is always
     * even. Their conjugate partners are at q=bitrev(n-k). Advancing p and
     * q in bit-reversed order avoids both a reversal pass and per-bin bitrev.
     */
    p = half;
    q = n - 1;
    for (i = 1; i < half; ++i) {
        zr = TFFT_RE(p);
        zi = TFFT_IM(p);
        nr = TFFT_RE(q);
        ni = TFFT_IM(q);

        /* A[k] = (Z[k] + conj(Z[n-k])) / 2 */
        ar = 0.5 * (zr + nr);
        ai = 0.5 * (zi - ni);

        /* B[k] = (Z[k] - conj(Z[n-k])) / (2i) */
        br = 0.5 * (zi + ni);
        bi = 0.5 * (nr - zr);

        if (ar * ar + ai * ai < threshold_squared)
            ++*n1_a;
        if (br * br + bi * bi < threshold_squared)
            ++*n1_b;

        if (i + 1 < half) {
            bit = half;
            while ((p & bit) != 0) {
                p ^= bit;
                bit >>= 1;
            }
            p ^= bit;

            bit = half;
            while ((q & bit) == 0) {
                q |= bit;
                bit >>= 1;
            }
            q &= ~bit;
        }
    }

#undef TFFT_RE
#undef TFFT_IM
    return 0;
}
