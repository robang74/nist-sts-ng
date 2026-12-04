# nist-sts-ng: experimental Test 16 using tinyfft paired DFT

This package adds an optional implementation of the NIST Discrete Fourier
Transform test (Test 7) as **Test 16**. It uses tinyfft's complex-to-complex
FFT to compute the DFTs of two real bitstreams in one complex transform.

Test 16 is an alternative implementation of the same statistical test. It is
not a new or statistically independent test. Test 7 is retained unchanged as
the reference implementation.

## What is included

- `install.py` — validates known integration anchors, backs up the project's
  files, registers Test 16 and updates the build system.
- `src/tests/discreteFourierTransformTinyfftPair.c` — complete Test 16 driver
  implementation, including worker pairing, per-stream result recording,
  reporting, metrics and odd-stream finalization.
- `src/tests/tinyfft_dft_pair.c` and `.h` — tinyfft adapter and paired-real-FFT
  kernel.
- `validation/` — direct-DFT reference harness and a stub tinyfft interface.
  The stub validates spectrum reconstruction and indexing; it is not a
  replacement for testing against the real tinyfft library.

## 1. Get the two source repositories

Apply this package to the `uchaosys` branch of:

`https://github.com/robang74/nist-sts-ng`

Place tinyfft at the top-level `third_party/tinyfft` directory. A Git submodule
is convenient:

```sh
git submodule add https://github.com/robang74/tinyfft.git third_party/tinyfft
```

Or clone/download the tinyfft source into that directory. The following files
must exist:

```text
third_party/tinyfft/tinyfft.c
third_party/tinyfft/tinyfft.h
third_party/tinyfft/tinyfft_avx.c
third_party/tinyfft/tinyfft_avx.h
```

For reproducible builds, pin the submodule to a specific tinyfft commit rather
than tracking a moving branch.

## 2. Install Test 16

From the NIST project root, run:

```sh
python3 /path/to/tinyfft-sts16-package/install.py .
```

The installer checks all expected source anchors before it modifies anything.
It refuses to overwrite a different file already present at any of the three
new-source destinations. It saves backups of modified project files using the
suffix `.tinyfft16.bak`.

The installer is intentionally tied to the current `uchaosys` source layout.
If the project has diverged, it stops at the first missing or ambiguous anchor
instead of applying a guessed edit. Review the project diff after installation.

## 3. Build

The default tinyfft backend is portable scalar C99:

```sh
make clobber
make -j"$(nproc)" TINYFFT_IMPL=scalar
```

To build the AVX/FMA implementation on an x86 CPU that supports both AVX and
FMA:

```sh
make clobber
make -j"$(nproc)" TINYFFT_IMPL=avx
```

Do not switch backend without cleaning first: both variants use the same NIST
object filenames, while the tinyfft archive itself is backend-specific. An
AVX/FMA build must only be run on a CPU that supports those instructions; there
is no runtime dispatch in this experimental integration.

FFTW3 remains a project dependency because Test 7 is retained. The tinyfft
archive is added alongside the existing FFTW link flags; it does not replace
FFTW for the rest of the application.

## 4. Select the test

Examples (raw binary input is the project's default):

```sh
# Test 16 only
./sts -t 16 -i 100 -S 1048576 -T 4 -s -w out16 random.bin

# Compare the original Test 7 and paired tinyfft Test 16 on the same streams
./sts -t 7,16 -i 100 -S 1048576 -T 4 -s -w compare random.bin
```

Selection rules:

- No `-t`: preserve the historical default suite, Tests 1 through 15. Test 16
  is opt-in.
- `-t 7`: original FFTW/legacy DFT test only.
- `-t 16`: tinyfft paired DFT only.
- `-t 7,16`: run both implementations for comparison.
- Explicit `-t 0`: run every registered test, 1 through 16.

Test 16 requires `n >= 1000` and a power-of-two bitcount. If the iteration
bitcount is not a power of two, Test 16 reports that it is disabled; Test 7
remains available for that input length.

With `-s`, Test 16 writes its per-stream statistics and p-values under the
`DFT-tinyfft-pair` result directory. Each statistics row includes the original
stream iteration number. The p-values are recorded individually for both
members of every pair. If the total stream count is odd, the final unpaired
stream is transformed as `x + i*x`, and only one result is recorded.

## 5. Design notes

For real input streams `a[j]` and `b[j]`, the kernel transforms
`z[j] = a[j] + i*b[j]`. Hermitian symmetry recovers both real-input spectra
from `Z[k]` and `conj(Z[n-k])`. Test 16 consumes tinyfft's bit-reversed output
in that order. It does not reorder the spectrum: Test 7 only counts how many
magnitudes fall below the threshold, so the order of the bins is immaterial.

The pending-stream mutex protects only the handoff of buffers and the saved
iteration index. FFT execution and spectrum reconstruction happen after the
mutex is released. Each worker owns a separate FFT workspace; the initialized
twiddle table is shared read-only.

The finalization callback runs after the worker threads have joined and before
p-values are written or metrics are assessed. It flushes an odd last stream,
even when `-s` is not enabled.

## 6. Kernel validation

The in-package harness compares paired counts with a separate direct DFT for
both streams, and also checks the duplicated-stream path used for an odd final
stream. It uses a test stub that emits mathematically computed DFT coefficients
in tinyfft's documented bit-reversed layout:

```sh
make -C /path/to/tinyfft-sts16-package/validation check
```

This validates the reconstruction formula and index traversal, not the actual
tinyfft implementation or end-to-end NIST application. Before relying on the
new backend, build the full project against the real tinyfft source and compare
Test 7 and Test 16 on identical datasets. Compare per-stream `N1` values and
p-values, then benchmark end-to-end throughput. No performance claim is made
by this package.

## 7. Rollback

The installer creates `.tinyfft16.bak` files next to each modified project
file. To roll back, restore those backups and remove the three added files from
`src/tests`. Remove `third_party/tinyfft` only if it was added solely for this
experiment. Inspect `git status` before removing anything so unrelated local
changes are preserved.
