#ifndef TEST_STUB_TINYFFT_H
#define TEST_STUB_TINYFFT_H
#include <complex.h>
void tfft_init(int k, double complex *w);
void tfft_fft(int k, double complex *A, const double complex *w);
#endif
