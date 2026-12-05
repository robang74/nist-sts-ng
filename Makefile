#!/usr/bin/env make
# (c) 2026, Roberto A. Foglietta <roberto.foglietta@gmail.com>, GPLv2
#
# sts - Stastical Test Suite

# This code has been heavily modified by the following people:
#
# 	Landon Curt Noll
# 	Tom Gilgan
#	Riccardo Paccagnella
#
# See the README.md and the initial comment in sts.c for more information.
#
# WE (THOSE LISTED ABOVE WHO HEAVILY MODIFIED THIS CODE) DISCLAIM ALL
# WARRANTIES WITH REGARD TO THIS SOFTWARE, INCLUDING ALL IMPLIED WARRANTIES
# OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL WE (THOSE LISTED ABOVE
# WHO HEAVILY MODIFIED THIS CODE) BE LIABLE FOR ANY SPECIAL, INDIRECT OR
# CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF
# USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
# OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
# PERFORMANCE OF THIS SOFTWARE.
#
# chongo (Landon Curt Noll, http://www.isthe.com/chongo/index.html) /\oo/\
#
# Share and enjoy! :-)

SHELL= bash
MAKE= make
NPRC= $(shell nproc)

# HomeBrew on macOS overrides (or lack of override is not found)
#
ifeq ($(homebrew_fftw),)
homebrew_fftw=$(shell echo $$(brew --cellar fftw 2>/dev/null)/$$(brew list --versions fftw 2>/dev/null| tr ' ' '\n' | tail -1))
endif
# if the above fails, it will set to /, so we turn / into empty string
ifeq ($(homebrew_fftw),/)
homebrew_fftw=
endif

ifeq ($(homebrew_fftw),)
LIBS= -L/usr/local/lib -pthread -lfftw3 -lm --static
LOC_INC= -I /usr/include -I /usr/global/include -I /usr/local/include
else
LIBS= -L${homebrew_fftw}/lib -pthread -lm --static
LOC_INC= -I /usr/include -I ${homebrew_fftw}/include
endif

# Legacy DFT implementation: this target does not require FFTW3 or tinyfft.
LEGACY_LIBS = -lm -pthread --static

# Variables passed to the normal (FFTW3) and legacy (internal DFT) builds.
PASSDOWN_VARS = LIBS='${LIBS}' LEGACY_LIBS='${LEGACY_LIBS}' homebrew_fftw='${homebrew_fftw}' LOC_INC='${LOC_INC}'
LEGACY_PASSDOWN = LIBS='' LEGACY_LIBS='${LEGACY_LIBS}' homebrew_fftw='' LOC_INC='${LOC_INC}'

# tinyfft is built and linked only by the dedicated "tinyfft" target.
TFFT_DIR := tinyfft
TFFT_BUILD_DIR := build/tinyfft
TINYFFT_IMPL ?= scalar
ifeq ($(TINYFFT_IMPL),avx)
TINYFFT_OBJ := $(TFFT_BUILD_DIR)/tinyfft_avx.o
TINYFFT_LIB_ROOT := $(TFFT_BUILD_DIR)/libtinyfft_avx.a
TINYFFT_CFLAGS := -I../tinyfft -DTINYFFT_USE_AVX
TINYFFT_BUILD_FLAGS := -O3 -std=c99 -mavx -mfma
else ifeq ($(TINYFFT_IMPL),scalar)
TINYFFT_OBJ := $(TFFT_BUILD_DIR)/tinyfft.o
TINYFFT_LIB_ROOT := $(TFFT_BUILD_DIR)/libtinyfft.a
TINYFFT_CFLAGS := -I../tinyfft
TINYFFT_BUILD_FLAGS := -O3 -std=c99
else
$(error TINYFFT_IMPL must be scalar or avx)
endif
TINYFFT_LIBS := ../$(TINYFFT_LIB_ROOT) -lm -pthread
TINYFFT_PASSDOWN = LIBS='' LOC_INC='${LOC_INC}' TINYFFT_CFLAGS='${TINYFFT_CFLAGS}' TINYFFT_LIBS='${TINYFFT_LIBS}'

SRC= src
SRCMAKE= $(MAKE) -C ${SRC} -j ${NPRC}

# default rules
#
all: sts

# debug_make allows you to deterlime how HomeBrew (or lack) impacts compilation
#
debug_make:
	@echo DEBUG: top level makefile debug:
	@echo
	@echo DEBUG: homebrew_fftw: ${homebrew_fftw}
	@echo DEBUG: LIBS: ${LIBS}
	@echo DEBUG: LOC_INC: ${LOC_INC}
	@echo DEBUG: PASSDOWN_VARS: ${PASSDOWN_VARS}
	@echo
	@echo DEBUG: calling lower level makefile debug:
	@echo
	$(SRCMAKE) $@ ${PASSDOWN_VARS}
	@echo
	@echo DEBUG: end of top level makefile debug

legacy:
	$(SRCMAKE) $@ ${LEGACY_PASSDOWN}

# A source archive from GitHub does not contain submodule objects. In a normal
# clone use git submodule update; for a source ZIP use a shallow clone fallback.
# The stamp is touched only after the subrepository is available.
.PHONY: sync resync tinyfft tinyfft-lib valgrindeach_tinyfft
.sync: .gitmodules
	@set -e; \
	if git rev-parse --is-inside-work-tree >/dev/null 2>&1; then \
		git submodule update --init --recursive --depth 32 --jobs $(NPRC); \
	elif [ ! -f $(TFFT_DIR)/tinyfft.c ] || [ ! -f $(TFFT_DIR)/tinyfft.h ] || \
	     [ ! -f $(TFFT_DIR)/tinyfft_avx.c ] || [ ! -f $(TFFT_DIR)/tinyfft_avx.h ]; then \
		rm -rf $(TFFT_DIR); \
		git clone --depth 1 --single-branch https://github.com/robang74/tinyfft.git $(TFFT_DIR); \
	fi; \
	for f in tinyfft.c tinyfft.h tinyfft_avx.c tinyfft_avx.h; do \
		test -f $(TFFT_DIR)/$$f || { echo "missing tinyfft source: $(TFFT_DIR)/$$f" >&2; exit 1; }; \
	done; \
	touch $@

# Force submodule synchronization after updating the superproject branch.
sync:
	@rm -f .sync
	@$(MAKE) .sync

resync: sync

$(TFFT_BUILD_DIR):
	mkdir -p $@

$(TFFT_BUILD_DIR)/tinyfft.o: $(TFFT_DIR)/tinyfft.c $(TFFT_DIR)/tinyfft.h | $(TFFT_BUILD_DIR)
	$(CC) $(TINYFFT_BUILD_FLAGS) -c -o $@ $<

$(TFFT_BUILD_DIR)/libtinyfft.a: $(TFFT_BUILD_DIR)/tinyfft.o
	$(AR) rcs $@ $<

$(TFFT_BUILD_DIR)/tinyfft_avx.o: $(TFFT_DIR)/tinyfft_avx.c $(TFFT_DIR)/tinyfft_avx.h | $(TFFT_BUILD_DIR)
	$(CC) $(TINYFFT_BUILD_FLAGS) -c -o $@ $<

$(TFFT_BUILD_DIR)/libtinyfft_avx.a: $(TFFT_BUILD_DIR)/tinyfft_avx.o
	$(AR) rcs $@ $<

# Recursive make is intentional: .sync must finish before Make parses the
# tinyfft source prerequisites (the submodule may not exist in a source ZIP).
tinyfft-lib: .sync
	@test -f $(TFFT_DIR)/tinyfft.c -a -f $(TFFT_DIR)/tinyfft.h -a \
		-f $(TFFT_DIR)/tinyfft_avx.c -a -f $(TFFT_DIR)/tinyfft_avx.h || { \
		rm -f .sync; $(MAKE) .sync; \
	}
	$(MAKE) $(TINYFFT_LIB_ROOT)

tinyfft: tinyfft-lib
	$(SRCMAKE) tinyfft ${TINYFFT_PASSDOWN}

valgrindeach_tinyfft: tinyfft
	$(SRCMAKE) valgrindeach_tinyfft ${TINYFFT_PASSDOWN}

sts:
	$(SRCMAKE) ../sts ${PASSDOWN_VARS}

sts_legacy_fft:
	$(SRCMAKE) ../sts_legacy_fft ${LEGACY_PASSDOWN}

${SRC}/sts:
	$(SRCMAKE) all ${PASSDOWN_VARS}

${SRC}/sts_legacy_fft:
	$(SRCMAKE) sts_legacy_fft ${LEGACY_PASSDOWN}

# utility rules
#
clean:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}
	rm -f sts sts_legacy_fft sts_tinyfft
	rm -rf $(TFFT_BUILD_DIR)
	rm -f $(TFFT_DIR)/*.o $(TFFT_DIR)/*.a

clobber:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}
	rm -f sts_tinyfft
	rm -rf $(TFFT_BUILD_DIR)
	rm -f $(TFFT_DIR)/*.o $(TFFT_DIR)/*.a

tags:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

ctags:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

picky:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

indent:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

valgrind:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

valgrindeach:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

minivalgrind:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

osxtest:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

mimiosxtest:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

rebuild:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

depend:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

install: all
	$(SRCMAKE) $@ ${PASSDOWN_VARS}
