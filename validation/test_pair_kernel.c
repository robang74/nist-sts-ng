/*
 * (c) 2026, Roberto A. Foglietta <roberto.foglietta@gmail.com>, GPLv2
 */

#define _POSIX_C_SOURCE 200112L
#include <complex.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "src/tests/tinyfft_dft_pair.h"
#include "tinyfft.h"

static size_t bitrev(size_t x, unsigned int k)
{
    size_t r = 0;
    unsigned int i;
    for (i = 0; i < k; ++i) {
        r = (r << 1) | (x & 1u);
        x >>= 1;
    }
    return r;
}

/* Reference-only stub: natural DFT is stored in tinyfft's documented
 * bit-reversed output layout. */
void tfft_init(int k, double complex *w)
{
    (void)k;
    (void)w;
}

void tfft_fft(int k, double complex *A, const double complex *w)
{
    size_t n = (size_t)1 << k;
    size_t j, f;
    double complex *out = malloc(n * sizeof(*out));
    if (!out) abort();
    for (f = 0; f < n; ++f) {
        double complex sum = 0.0;
        for (j = 0; j < n; ++j) {
            double angle = -2.0 * acos(-1.0) * (double)(f*j) / (double)n;
            sum += A[j] * (cos(angle) + I*sin(angle));
        }
        out[bitrev(f, (unsigned int)k)] = sum;
    }
    memcpy(A, out, n * sizeof(*out));
    free(out);
    (void)w;
}

static long direct_n1(const uint8_t *bits, size_t n, double th2)
{
    size_t k, j;
    long n1 = 0;
    const double pi2 = 2.0 * acos(-1.0);
    for (k = 0; k < n/2; ++k) {
        double re = 0.0, im = 0.0;
        for (j = 0; j < n; ++j) {
            double x = bits[j] ? 1.0 : -1.0;
            double a = -pi2 * (double)(k*j) / (double)n;
            re += x*cos(a);
            im += x*sin(a);
        }
        if (re*re + im*im < th2)
            ++n1;
    }
    return n1;
}

int main(void)
{
    unsigned int k;
    unsigned int seed = 0x5eed1234u;
    for (k = 1; k <= 9; ++k) {
        size_t n = (size_t)1 << k;
        size_t i;
        uint8_t *a = malloc(n), *b = malloc(n);
        double th2 = log(20.0) * (double)n;
        long got_a, got_b;
        struct tinyfft_dft_pair_plan *plan;
        struct tinyfft_dft_pair_workspace *ws;
        if (!a || !b) abort();
        for (i = 0; i < n; ++i) {
            seed = seed * 1664525u + 1013904223u;
            a[i] = (uint8_t)(seed >> 31);
            seed = seed * 1664525u + 1013904223u;
            b[i] = (uint8_t)(seed >> 31);
        }
        plan = tinyfft_dft_pair_plan_create(n);
        ws = tinyfft_dft_pair_workspace_create(plan);
        if (!plan || !ws) abort();
        if (tinyfft_dft_pair_count(plan, ws, a, b, th2, &got_a, &got_b)) abort();
        if (got_a != direct_n1(a, n, th2) || got_b != direct_n1(b, n, th2)) {
            fprintf(stderr, "paired mismatch n=%zu got=%ld,%ld expected=%ld,%ld\n",
                    n, got_a, got_b, direct_n1(a,n,th2), direct_n1(b,n,th2));
            return 1;
        }
        if (tinyfft_dft_pair_count(plan, ws, a, NULL, th2, &got_a, &got_b)) abort();
        if (got_a != direct_n1(a, n, th2) || got_b != direct_n1(a, n, th2)) {
            fprintf(stderr, "single mismatch n=%zu got=%ld,%ld expected=%ld\n",
                    n, got_a, got_b, direct_n1(a,n,th2));
            return 1;
        }
        tinyfft_dft_pair_workspace_destroy(ws);
        tinyfft_dft_pair_plan_destroy(plan);
        free(a); free(b);
        printf("n=%zu: PASS\n", n);
    }
    return 0;
}
