# Test 16: paired DFT through tinyfft

Test 16 is an optional paired implementation of the NIST Discrete Fourier Transform test. It combines two independent real bitstreams into one complex transform and recovers the individual spectra using Hermitian symmetry. Test 7 remains available as the reference implementation.

## Build and synchronization

The tinyfft library is a Git submodule at `tinyfft/`. The top-level Makefile synchronizes it through the `.sync` stamp when `make tinyfft` is requested. To force a refresh after updating the superproject branch, run `make sync`.

The normal `make` target remains the FFTW3 build. The `make legacy` target uses the existing internal DFT and does not fetch or link tinyfft. The dedicated `make tinyfft` target builds `sts_tinyfft` with `-DLEGACY_FFT -D_USE_TINY_FFT`; Test 7 therefore uses the internal DFT implementation while Test 16 uses tinyfft. No FFTW3 header or library is required by that target.

The portable scalar tinyfft implementation is the default. Use `make tinyfft TINYFFT_IMPL=avx` to select the AVX/FMA implementation on a compatible CPU. Run `make clean` before switching backend so the separate target objects are rebuilt consistently. The static library and its object file are stored under `build/tinyfft/`, outside the submodule, so building does not dirty the tinyfft checkout.

## Test selection

In the standard and legacy executables, tests 1 through 15 are available. In `sts_tinyfft`, Test 16 is compiled in and can be selected with `-t 16`; `-t 7,16` runs both DFT implementations on the same input streams, and explicit `-t 0` selects all 16 tests. Omitting `-t` preserves the historical default suite (tests 1 through 15).

Test 16 requires a power-of-two bitcount no smaller than `MIN_LENGTH_FFT`. If the bitcount is not supported, Test 16 disables itself; Test 7 is still available. If an odd number of streams is processed, the final unpaired stream is handled as `x + i*x` and only one result is recorded.

## Algorithm

For real input streams `a[j]` and `b[j]`, the kernel transforms `z[j] = a[j] + i*b[j]`. Hermitian symmetry recovers both real-input spectra from `Z[k]` and `conj(Z[n-k])`. The kernel consumes tinyfft's bit-reversed output without reordering it: the DFT test only counts magnitudes below the threshold, so the frequency-bin order is immaterial.

A shared immutable twiddle table is used by per-worker workspaces. The pairing mutex protects only the pending-stream handoff; transform execution and spectrum reconstruction occur after releasing it.
