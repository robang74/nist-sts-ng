/*
 * (c) 2026, Roberto A. Foglietta <roberto.foglietta@gmail.com>, GPLv2
 *
 ****************************************************************************
 * Test 16: paired real-input DFTs carried by one tinyfft complex FFT.
 *
 * This is an alternative implementation of the NIST DFT test, not a new
 * statistical test. Test 7 remains unchanged and is the reference path.
 ****************************************************************************/

#ifndef _USE_TINY_FFT
#error "Test 16 requires -D_USE_TINY_FFT"
#endif

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../utils/externs.h"
#include "../utils/utilities.h"
#include "../utils/cephes.h"
#include "../utils/debug.h"
#include "tinyfft_dft_pair.h"

static const enum test test_num = TEST_DFT_TINYFFT_PAIR;

struct tinyfft_dft_pair_private_stats {
    long int iteration;
    bool success;
    long int N_1;
    double N_0;
    double d;
};

struct tinyfft_dft_pair_context {
    size_t n;
    long int worker_count;
    double threshold_squared;
    double N_0;
    double denominator;
    struct tinyfft_dft_pair_plan *plan;
    struct tinyfft_dft_pair_workspace **workspaces;
    BitSequence *pending_bits;
    BitSequence **stash_bits;
    BitSequence **buffers;       /* Owns backing allocations; role pointers may swap. */
    long int pending_iteration;
    bool pending;
    pthread_mutex_t pending_mutex;
    bool pending_mutex_initialized;
    BitSequence **first_bits;
};

static void
TinyFFTDFTPair_record(struct state *state, pthread_mutex_t *mutex,
                      long int iteration, long int n1, bool valid,
                      double N_0, double denominator)
{
    struct tinyfft_dft_pair_private_stats stat;
    double p_value = NON_P_VALUE;

    memset(&stat, 0, sizeof(stat));
    stat.iteration = iteration;
    stat.N_0 = N_0;
    stat.N_1 = valid ? n1 : -1;

    if (valid) {
        stat.d = ((double)n1 - stat.N_0) / denominator;
        p_value = erfc(fabs(stat.d) / state->c.sqrt2);
    } else {
        stat.d = NAN;
    }

    if (mutex != NULL)
        pthread_mutex_lock(mutex);

    state->count[test_num]++;
    if (valid) {
        state->valid[test_num]++;
        if (!isfinite(p_value) || p_value < 0.0 || p_value > 1.0) {
            state->failure[test_num]++;
            stat.success = false;
            warn(__func__, "iteration %ld of %s[%d] produced invalid p-value %.17g",
                 iteration, state->testNames[test_num], test_num, p_value);
        } else {
            state->valid_p_val[test_num]++;
            if (p_value < state->tp.alpha) {
                state->failure[test_num]++;
                stat.success = false;
            } else {
                state->success[test_num]++;
                stat.success = true;
            }
        }
    } else {
        stat.success = false;
    }

    if (state->resultstxtFlag && state->stats[test_num] != NULL)
        append_value(state->stats[test_num], &stat);
    append_value(state->p_val[test_num], &p_value);

    if (mutex != NULL)
        pthread_mutex_unlock(mutex);
}

static void
TinyFFTDFTPair_release_context(struct tinyfft_dft_pair_context *ctx)
{
    long int i;

    if (ctx == NULL)
        return;

    if (ctx->workspaces != NULL) {
        for (i = 0; i < ctx->worker_count; ++i)
            tinyfft_dft_pair_workspace_destroy(ctx->workspaces[i]);
    }
    if (ctx->buffers != NULL) {
        for (i = 0; i < 1 + 2 * ctx->worker_count; ++i)
            free(ctx->buffers[i]);
    }
    free(ctx->buffers);
    free(ctx->first_bits);
    free(ctx->stash_bits);
    free(ctx->workspaces);
    tinyfft_dft_pair_plan_destroy(ctx->plan);
    if (ctx->pending_mutex_initialized)
        pthread_mutex_destroy(&ctx->pending_mutex);
    free(ctx);
}

void
TinyFFTDFTPair_init(struct state *state)
{
    struct tinyfft_dft_pair_context *ctx;
    size_t n;
    long int tid;
    unsigned int k;

    if (state == NULL)
        err(70, __func__, "state arg is NULL");
    if (!state->testVector[test_num])
        return;

    n = (size_t)state->tp.n;
    if (n < MIN_LENGTH_FFT) {
        warn(__func__, "disabling %s[%d]: n=%zu is below the DFT minimum %d",
             state->testNames[test_num], test_num, n, MIN_LENGTH_FFT);
        state->testVector[test_num] = false;
        return;
    }
    if (state->runMode != MODE_ASSESS_ONLY &&
        (n < 2 || (n & (n - 1)) != 0 || n > (size_t)INT_MAX)) {
        warn(__func__, "disabling %s[%d]: tinyfft requires a power-of-two bitcount no larger than INT_MAX; got %ld",
             state->testNames[test_num], test_num, state->tp.n);
        state->testVector[test_num] = false;
        return;
    }
    if (state->resultstxtFlag) {
        state->subDir[test_num] = precheckSubdir(state, state->testNames[test_num]);
        dbg(DBG_HIGH, "%s[%d] will use subdir: %s", state->testNames[test_num],
            test_num, state->subDir[test_num]);
    }

    if (state->resultstxtFlag) {
        state->stats[test_num] = create_dyn_array(
            sizeof(struct tinyfft_dft_pair_private_stats), DEFAULT_CHUNK,
            state->tp.numOfBitStreams, false);
        if (state->stats[test_num] == NULL)
            errp(70, __func__, "cannot allocate per-stream statistics array");
    }
    state->p_val[test_num] = create_dyn_array(sizeof(double), DEFAULT_CHUNK,
                                               state->tp.numOfBitStreams, false);
    if (state->p_val[test_num] == NULL)
        errp(70, __func__, "cannot allocate p-value array");

    state->datatxt_fmt[test_num] = data_filename_format(state->partitionCount[test_num]);
    if (state->datatxt_fmt[test_num] == NULL)
        err(70, __func__, "cannot create data filename format");

    /* Assess-only mode consumes existing p-values and needs no FFT resources. */
    if (state->runMode == MODE_ASSESS_ONLY)
        return;

    if (!state->cSetup)
        err(70, __func__, "test constants were not initialized");
    if (state->numberOfThreads < 1)
        err(70, __func__, "numberOfThreads must be positive");

    for (k = 0; ((size_t)1 << k) < n; ++k)
        ;

    ctx = calloc(1, sizeof(*ctx));
    if (ctx == NULL)
        errp(70, __func__, "cannot allocate tinyfft pair context");
    ctx->n = n;
    ctx->worker_count = state->numberOfThreads;
    ctx->N_0 = (double)0.95 * (double)n / 2.0;
    ctx->threshold_squared = log(20.0) * (double)n;
    ctx->denominator = sqrt((double)n / 4.0 * 0.95 * 0.05);

    if (pthread_mutex_init(&ctx->pending_mutex, NULL) != 0) {
        free(ctx);
        err(70, __func__, "cannot initialize pending-pair mutex");
    }
    ctx->pending_mutex_initialized = true;

    ctx->plan = tinyfft_dft_pair_plan_create(n);
    if (ctx->plan == NULL) {
        int saved_errno = errno;
        TinyFFTDFTPair_release_context(ctx);
        errno = saved_errno;
        errp(70, __func__, "cannot initialize tinyfft plan for n=%zu", n);
    }

    if ((size_t)ctx->worker_count > (SIZE_MAX / sizeof(*ctx->buffers) - 1) / 2) {
        TinyFFTDFTPair_release_context(ctx);
        err(70, __func__, "worker count overflows tinyfft buffer pool size");
    }
    ctx->buffers = calloc(1 + 2 * (size_t)ctx->worker_count, sizeof(*ctx->buffers));
    ctx->workspaces = calloc((size_t)ctx->worker_count, sizeof(*ctx->workspaces));
    ctx->first_bits = calloc((size_t)ctx->worker_count, sizeof(*ctx->first_bits));
    ctx->stash_bits = calloc((size_t)ctx->worker_count, sizeof(*ctx->stash_bits));
    if (ctx->buffers == NULL || ctx->workspaces == NULL ||
        ctx->first_bits == NULL || ctx->stash_bits == NULL) {
        TinyFFTDFTPair_release_context(ctx);
        errp(70, __func__, "cannot allocate tinyfft pairing buffers");
    }

    ctx->pending_bits = ctx->buffers[0] = malloc(n);
    if (ctx->pending_bits == NULL) {
        TinyFFTDFTPair_release_context(ctx);
        errp(70, __func__, "cannot allocate tinyfft pending buffer");
    }
    for (tid = 0; tid < ctx->worker_count; ++tid) {
        ctx->first_bits[tid] = ctx->buffers[1 + tid] = malloc(n);
        ctx->stash_bits[tid] = ctx->buffers[1 + ctx->worker_count + tid] = malloc(n);
        ctx->workspaces[tid] = tinyfft_dft_pair_workspace_create(ctx->plan);
        if (ctx->workspaces[tid] == NULL || ctx->first_bits[tid] == NULL ||
            ctx->stash_bits[tid] == NULL) {
            TinyFFTDFTPair_release_context(ctx);
            errp(70, __func__, "cannot allocate tinyfft workspace for worker %ld", tid);
        }
    }

    state->tinyfft_dft_pair_private = ctx;
    dbg(DBG_MED, "initialized test 16: n=%zu, k=%u, workers=%ld, backend=%s",
        n, k, ctx->worker_count,
#ifdef TINYFFT_USE_AVX
        "AVX/FMA"
#else
        "scalar"
#endif
        );
}

void
TinyFFTDFTPair_iterate(struct thread_state *thread_state)
{
    struct state *state;
    struct tinyfft_dft_pair_context *ctx;
    struct tinyfft_dft_pair_workspace *ws;
    const BitSequence *current;
    long int tid;
    long int current_iteration;
    long int first_iteration;
    long int n1_a = 0;
    long int n1_b = 0;
    size_t i;
    bool valid = true;
    int rc;

    if (thread_state == NULL)
        err(71, __func__, "thread_state arg is NULL");
    state = thread_state->global_state;
    if (state == NULL)
        err(71, __func__, "global state is NULL");
    if (!state->testVector[test_num])
        return;

    tid = thread_state->thread_id;
    if (tid < 0 || tid >= state->numberOfThreads)
        err(71, __func__, "thread id %ld is outside [0,%ld)", tid, state->numberOfThreads);
    current = state->epsilon[tid];
    if (current == NULL)
        err(71, __func__, "current worker bitstream is NULL");

    ctx = state->tinyfft_dft_pair_private;
    if (ctx == NULL) {
        /* This can only occur in assess-only mode, where iterate is not used. */
        err(71, __func__, "tinyfft context is not initialized");
    }

    current_iteration = thread_state->iteration_being_done + 1;
    for (i = 0; i < ctx->n; ++i) {
        if (current[i] > 1) {
            valid = false;
            break;
        }
    }
    if (!valid) {
        TinyFFTDFTPair_record(state, thread_state->mutex, current_iteration,
                              -1, false, ctx->N_0, ctx->denominator);
        return;
    }

    /*
     * Pair streams without copying a whole bitstream while holding the
     * pairing mutex. The first check handles the common pair-ready case.
     */
    pthread_mutex_lock(&ctx->pending_mutex);
    if (ctx->pending) {
        BitSequence *swap = ctx->pending_bits;

        ctx->pending_bits = ctx->first_bits[tid];
        ctx->first_bits[tid] = swap;
        first_iteration = ctx->pending_iteration;
        ctx->pending = false;
        pthread_mutex_unlock(&ctx->pending_mutex);
    } else {
        pthread_mutex_unlock(&ctx->pending_mutex);

        /* Only an unpaired (or racing) stream needs staging storage. */
        memcpy(ctx->stash_bits[tid], current, ctx->n);

        pthread_mutex_lock(&ctx->pending_mutex);
        if (!ctx->pending) {
            BitSequence *swap = ctx->pending_bits;

            ctx->pending_bits = ctx->stash_bits[tid];
            ctx->stash_bits[tid] = swap;
            ctx->pending_iteration = current_iteration;
            ctx->pending = true;
            pthread_mutex_unlock(&ctx->pending_mutex);
            return;
        }

        /* Another worker deposited a stream while this one was copied. */
        {
            BitSequence *swap = ctx->pending_bits;

            ctx->pending_bits = ctx->first_bits[tid];
            ctx->first_bits[tid] = swap;
        }
        first_iteration = ctx->pending_iteration;
        ctx->pending = false;
        pthread_mutex_unlock(&ctx->pending_mutex);

        current = ctx->stash_bits[tid];
    }

    ws = ctx->workspaces[tid];
    rc = tinyfft_dft_pair_count(ctx->plan, ws, ctx->first_bits[tid], current,
                                ctx->threshold_squared, &n1_a, &n1_b);
    if (rc != 0)
        err(71, __func__, "tinyfft paired transform failed: %s", strerror(rc));

    TinyFFTDFTPair_record(state, thread_state->mutex, first_iteration,
                          n1_a, true, ctx->N_0, ctx->denominator);
    TinyFFTDFTPair_record(state, thread_state->mutex, current_iteration,
                          n1_b, true, ctx->N_0, ctx->denominator);
}

static void
TinyFFTDFTPair_flush_odd_stream(struct state *state)
{
    struct tinyfft_dft_pair_context *ctx = state->tinyfft_dft_pair_private;
    long int iteration;
    long int n1_a = 0;
    long int unused_n1_b = 0;
    int rc;

    if (ctx == NULL)
        return;

    pthread_mutex_lock(&ctx->pending_mutex);
    if (!ctx->pending) {
        pthread_mutex_unlock(&ctx->pending_mutex);
        return;
    }
    ctx->pending = false;
    iteration = ctx->pending_iteration;
    pthread_mutex_unlock(&ctx->pending_mutex);

    /* A + i*A yields A in both recovered real spectra; record only one. */
    rc = tinyfft_dft_pair_count(ctx->plan, ctx->workspaces[0],
                                ctx->pending_bits, NULL,
                                ctx->threshold_squared,
                                &n1_a, &unused_n1_b);
    if (rc != 0)
        err(72, __func__, "tinyfft final single-stream transform failed: %s", strerror(rc));

    /* All workers have joined before the print phase, so no state mutex is needed. */
    TinyFFTDFTPair_record(state, NULL, iteration, n1_a, true,
                          ctx->N_0, ctx->denominator);
}

void
TinyFFTDFTPair_finish(struct state *state)
{
    if (state == NULL)
        err(72, __func__, "state arg is NULL");
    if (!state->testVector[test_num])
        return;
    TinyFFTDFTPair_flush_odd_stream(state);
}

void
TinyFFTDFTPair_print(struct state *state)
{
    struct tinyfft_dft_pair_private_stats *stat;
    FILE *stats = NULL;
    FILE *results = NULL;
    char *stats_path = NULL;
    char *results_path = NULL;
    long int i;
    int io_ret;

    if (state == NULL)
        err(72, __func__, "state arg is NULL");
    if (!state->testVector[test_num])
        return;

    if (!state->resultstxtFlag)
        return;
    if (state->stats[test_num] == NULL || state->p_val[test_num] == NULL)
        err(72, __func__, "statistics arrays are not initialized");
    if (state->stats[test_num]->count != state->p_val[test_num]->count)
        err(72, __func__, "stats count %ld differs from p-value count %ld",
            state->stats[test_num]->count, state->p_val[test_num]->count);
    if (state->p_val[test_num]->count != state->tp.numOfBitStreams)
        warn(__func__, "test 16 recorded %ld p-values for %ld input streams",
             state->p_val[test_num]->count, state->tp.numOfBitStreams);

    stats_path = filePathName(state->subDir[test_num], "stats.txt");
    results_path = filePathName(state->subDir[test_num], "results.txt");
    if (stats_path == NULL || results_path == NULL)
        errp(72, __func__, "cannot allocate output file paths");
    stats = openTruncate(stats_path);
    results = openTruncate(results_path);

    if (fprintf(stats, "# iteration\tN1\tN0\td\tp-value\tpass\n") < 0)
        errp(72, __func__, "cannot write stats header");
    for (i = 0; i < state->p_val[test_num]->count; ++i) {
        double p_value = get_value(state->p_val[test_num], double, i);
        stat = addr_value(state->stats[test_num],
                          struct tinyfft_dft_pair_private_stats, i);
        if (fprintf(stats, "%ld\t%ld\t%.9f\t%.9f\t%.12g\t%s\n",
                    stat->iteration, stat->N_1, stat->N_0, stat->d,
                    p_value, stat->success ? "SUCCESS" : "FAILURE") < 0)
            errp(72, __func__, "cannot write stats record %ld", i);
        if (fprintf(results, "%.12g\n", p_value) < 0)
            errp(72, __func__, "cannot write p-value record %ld", i);
    }

    errno = 0;
    io_ret = fflush(stats);
    if (io_ret != 0)
        errp(72, __func__, "cannot flush %s", stats_path);
    io_ret = fclose(stats);
    stats = NULL;
    if (io_ret != 0)
        errp(72, __func__, "cannot close %s", stats_path);

    errno = 0;
    io_ret = fflush(results);
    if (io_ret != 0)
        errp(72, __func__, "cannot flush %s", results_path);
    io_ret = fclose(results);
    results = NULL;
    if (io_ret != 0)
        errp(72, __func__, "cannot close %s", results_path);

    free(stats_path);
    free(results_path);
}

void
TinyFFTDFTPair_metrics(struct state *state)
{
    long int *freq_per_bin;
    long int sample_count = 0;
    long int too_low = 0;
    long int pass_count;
    long int i;
    long int bins;
    double p_value;
    double expected;
    double chi2 = 0.0;
    double uniformity = 0.0;
    double p_hat;
    double proportion_min = 0.0;
    double proportion_max = 0.0;
    bool uniformity_passed;
    bool proportion_passed;
    int io_ret;

    if (state == NULL)
        err(73, __func__, "state arg is NULL");
    if (!state->testVector[test_num])
        return;
    if (state->p_val[test_num] == NULL)
        err(73, __func__, "p-value array is NULL");

    bins = state->tp.uniformity_bins;
    if (bins < 1)
        err(73, __func__, "uniformity_bins must be positive");
    freq_per_bin = calloc((size_t)bins, sizeof(*freq_per_bin));
    if (freq_per_bin == NULL)
        errp(73, __func__, "cannot allocate %ld uniformity bins", bins);

    for (i = 0; i < state->p_val[test_num]->count; ++i) {
        p_value = get_value(state->p_val[test_num], double, i);
        if (p_value == NON_P_VALUE)
            continue;
        if (!isfinite(p_value) || p_value < 0.0 || p_value > 1.0)
            continue;
        ++sample_count;
        if (p_value < state->tp.alpha)
            ++too_low;
        if (p_value >= 1.0)
            ++freq_per_bin[bins - 1];
        else
            ++freq_per_bin[(long int)floor(p_value * (double)bins)];
    }

    expected = (double)sample_count / (double)bins;
    if (expected > 0.0 && bins > 1) {
        for (i = 0; i < bins; ++i) {
            double delta = (double)freq_per_bin[i] - expected;
            chi2 += delta * delta / expected;
        }
        uniformity = cephes_igamc(((double)bins - 1.0) / 2.0, chi2 / 2.0);
    }

    pass_count = sample_count - too_low;
    p_hat = 1.0 - state->tp.alpha;
    if (sample_count > 0) {
        double spread = 3.0 * sqrt((p_hat * state->tp.alpha) /
                                   (double)sample_count) * (double)sample_count;
        proportion_min = p_hat * (double)sample_count - spread;
        proportion_max = p_hat * (double)sample_count + spread;
    }

    uniformity_passed = sample_count > 0 && bins > 1 &&
                        uniformity >= state->tp.uniformity_level;
    proportion_passed = sample_count > 0 &&
                        (double)pass_count >= proportion_min &&
                        (double)pass_count <= proportion_max;

    if (!proportion_passed && !uniformity_passed)
        state->metric_results.tinyfft_dft_pair = FAILED_BOTH;
    else if (!proportion_passed)
        state->metric_results.tinyfft_dft_pair = FAILED_PROPORTION;
    else if (!uniformity_passed)
        state->metric_results.tinyfft_dft_pair = FAILED_UNIFORMITY;
    else {
        state->metric_results.tinyfft_dft_pair = PASSED_BOTH;
        state->successful_tests++;
    }

    if (sample_count > state->maxGeneralSampleSize)
        state->maxGeneralSampleSize = sample_count;

    if (state->finalRept != NULL) {
        for (i = 0; i < bins; ++i) {
            io_ret = fprintf(state->finalRept, "%3ld ", freq_per_bin[i]);
            if (io_ret <= 0)
                errp(73, __func__, "error writing uniformity bins to finalRept");
        }
        if (expected <= 0.0 || bins <= 1)
            io_ret = fprintf(state->finalRept, "    ----    ");
        else
            io_ret = fprintf(state->finalRept, " %8.6f   ", uniformity);
        if (io_ret <= 0)
            errp(73, __func__, "error writing uniformity result to finalRept");

        if (sample_count == 0)
            io_ret = fprintf(state->finalRept, " ------     %s\n", state->testNames[test_num]);
        else
            io_ret = fprintf(state->finalRept, "%4ld/%-4ld   %s\n",
                             pass_count, sample_count, state->testNames[test_num]);
        if (io_ret <= 0)
            errp(73, __func__, "error writing proportion result to finalRept");
    }

    free(freq_per_bin);
}

void
TinyFFTDFTPair_destroy(struct state *state)
{
    if (state == NULL)
        err(74, __func__, "state arg is NULL");
    if (!state->testVector[test_num] && state->tinyfft_dft_pair_private == NULL)
        return;

    TinyFFTDFTPair_release_context(state->tinyfft_dft_pair_private);
    state->tinyfft_dft_pair_private = NULL;

    if (state->stats[test_num] != NULL) {
        free_dyn_array(state->stats[test_num]);
        free(state->stats[test_num]);
        state->stats[test_num] = NULL;
    }
    if (state->p_val[test_num] != NULL) {
        free_dyn_array(state->p_val[test_num]);
        free(state->p_val[test_num]);
        state->p_val[test_num] = NULL;
    }
    if (state->datatxt_fmt[test_num] != NULL) {
        free(state->datatxt_fmt[test_num]);
        state->datatxt_fmt[test_num] = NULL;
    }
    if (state->subDir[test_num] != NULL) {
        free(state->subDir[test_num]);
        state->subDir[test_num] = NULL;
    }
}
