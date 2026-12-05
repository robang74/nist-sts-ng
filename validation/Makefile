# (c) 2026, Roberto A. Foglietta <roberto.foglietta@gmail.com>, GPLv2

CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -Werror -pedantic -std=c99
CPPFLAGS += -D_USE_TINY_FFT -I.. -Istubs
LDLIBS += -lm

.PHONY: all check clean
all: test_pair_kernel

test_pair_kernel: test_pair_kernel.c ../src/tests/tinyfft_dft_pair.c ../src/tests/tinyfft_dft_pair.h stubs/tinyfft.h
	$(CC) $(CPPFLAGS) $(CFLAGS) test_pair_kernel.c ../src/tests/tinyfft_dft_pair.c $(LDLIBS) -o $@

check: test_pair_kernel
	./test_pair_kernel

clean:
	rm -f test_pair_kernel test_pair_kernel_asan
