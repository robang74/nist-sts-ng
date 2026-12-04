/*
 * (c) 2026, Roberto A. Foglietta <roberto.foglietta@gmail.com>, GPLv2
 */

#include "tinyfft_dft_pair.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>

#include "tinyfft_avx.h"

/*
 * tinyfft returns the complex spectrum in bit-reversed index order.
 *
 * For two real sequences a[] and b[], pack them as:
 *
 *     z[j] = a[j] + i*b[j]
 *
 * The complex transform is:
 *
 *     Z[k] = A[k] + i*B[k]
 *
 * Since A and B are transforms of real sequences, their spectra have
 * Hermitian symmetry. For 0 < k < n/2, let:
 *
 *     Z[k]   = ar + i*ai
 *     Z[n-k] = nr + i*ni
 *
 * Then:
 *
 *     A[k] = ((ar + nr) + i*(ai - ni)) / 2
 *     B[k] = ((ai + ni) + i*(nr - ar)) / 2
 *
 * The DFT test only needs to know whether |A[k]| and |B[k]| are below
 * threshold. Comparing squared magnitudes avoids one sqrt per frequency:
 *
 *     |A[k]|^2 < threshold^2
 *     |B[k]|^2 < threshold^2
 *
 * The DC bin (k == 0) is real for both input sequences and is handled
 * separately. The Nyquist bin (k == n/2) is not counted by this project's
 * current N1 loop, which examines k in [0, n/2).
 */
int
 tinyfft_dft_pair_count_avx(unsigned int k, size_t n,
                            const uint8_t *bits_a,
                            const uint8_t *bits_b,
                            double *xr, double *xi,
                            const double complex *w,
                            double threshold,
                            long *n1_a, long *n1_b)
{
    size_t i;
    size_t p;
    size_t q;
    size_t bit;
    size_t half;
    size_t expected_n;
    double threshold2;

    if (k == 0 || k > 30 || n == 0 || n > (size_t)INT_MAX)
        return EINVAL;

    expected_n = (size_t)1U << k;
    if (n != expected_n || (n & (n - 1)) != 0)
        return EINVAL;

    if (bits_a == NULL || bits_b == NULL || xr == NULL || xi == NULL ||
        w == NULL || n1_a == NULL || n1_b == NULL ||
        !isfinite(threshold) || threshold <= 0.0)
        return EINVAL;

    /* tinyfft_avx uses aligned 256-bit loads and stores for xr and xi. */
    if ((((uintptr_t)xr | (uintptr_t)xi) & (uintptr_t)31) != 0)
        return EINVAL;

    for (i = 0; i < n; ++i) {
        if (bits_a[i] > 1 || bits_b[i] > 1)
            return EINVAL;
        xr[i] = bits_a[i] ? 1.0 : -1.0;
        xi[i] = bits_b[i] ? 1.0 : -1.0;
    }

    tfft_fft_avx((int)k, xr, xi, w);

    threshold2 = threshold * threshold;
    half = n >> 1;
    *n1_a = (xr[0] * xr[0] < threshold2) ? 1 : 0;
    *n1_b = (xi[0] * xi[0] < threshold2) ? 1 : 0;

    /*
     * At k=1, bit_reverse(k) is n/2 and bit_reverse(n-k) is n-1.
     * Advance both reversed indices in O(1) amortized time per bin.
     */
    p = half;
    q = n - 1;

    for (i = 1; i < half; ++i) {
        double zr = xr[p];
        double zi = xi[p];
        double nr = xr[q];
        double ni = xi[q];
        double ar = 0.5 * (zr + nr);
        double ai = 0.5 * (zi - ni);
        double br = 0.5 * (zi + ni);
        double bi = 0.5 * (nr - zr);

        if (ar * ar + ai * ai < threshold2)
            ++*n1_a;
        if (br * br + bi * bi < threshold2)
            ++*n1_b;

        if (i + 1 < half) {
            /* p = bit_reverse(i + 1): increment in bit-reversed order. */
            bit = half;
            while ((p & bit) != 0) {
                p ^= bit;
                bit >>= 1;
            }
            p ^= bit;

            /* q = bit_reverse(n - i - 1): decrement in bit-reversed order. */
            bit = half;
            while ((q & bit) == 0) {
                q |= bit;
                bit >>= 1;
            }
            q &= ~bit;
        }
    }

    return 0;
}
