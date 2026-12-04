#!/usr/bin/env make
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
LIBS= -L/usr/local/lib -pthread -lm --static
LOC_INC= -I /usr/include -I /usr/global/include -I /usr/local/include
else
LIBS= -L${homebrew_fftw}/lib -lfftw3 -pthread -lm --static
LOC_INC= -I /usr/include -I ${homebrew_fftw}/include
endif

# tinyfft backend used by the optional paired-DFT test.
# The portable scalar implementation is the default; AVX/FMA can be selected
# explicitly with TINYFFT_IMPL=avx on a compatible CPU.
#
TFFT_DIR := tinyfft
TINYFFT_IMPL ?= scalar

ifeq ($(TINYFFT_IMPL),avx)
TINYFFT_OBJ := $(TFFT_DIR)/tinyfft_avx.o
TINYFFT_LIB_ROOT := $(TFFT_DIR)/libtinyfft_avx.a
TINYFFT_CFLAGS := -I../tinyfft -DTINYFFT_USE_AVX
TINYFFT_BUILD_FLAGS := -O3 -std=c99 -mavx -mfma
else ifeq ($(TINYFFT_IMPL),scalar)
TINYFFT_OBJ := $(TFFT_DIR)/tinyfft.o
TINYFFT_LIB_ROOT := $(TFFT_DIR)/libtinyfft.a
TINYFFT_CFLAGS := -I../tinyfft
TINYFFT_BUILD_FLAGS := -O3 -std=c99
else
$(error TINYFFT_IMPL must be scalar or avx)
endif

# Paths are relative to the src/ working directory for the linker/compiler.
TINYFFT_LIB := ../$(TINYFFT_LIB_ROOT)
LIBS += $(TINYFFT_LIB) -lm
LEGACY_LIBS := $(TINYFFT_LIB) -lm -pthread --static

# make variables we pass down to override make variables set in the lower level makefile
#
PASSDOWN_VARS= LIBS='${LIBS}' LEGACY_LIBS='${LEGACY_LIBS}' homebrew_fftw='${homebrew_fftw}' LOC_INC='${LOC_INC}' TINYFFT_CFLAGS='${TINYFFT_CFLAGS}'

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

legacy: tinyfft-lib
	$(SRCMAKE) $@ ${PASSDOWN_VARS}

$(TFFT_DIR)/tinyfft.o: $(TFFT_DIR)/tinyfft.c $(TFFT_DIR)/tinyfft.h
	$(CC) -O3 -std=c99 -c -o $@ $<

$(TFFT_DIR)/libtinyfft.a: $(TFFT_DIR)/tinyfft.o
	$(AR) rcs $@ $<

$(TFFT_DIR)/tinyfft_avx.o: $(TFFT_DIR)/tinyfft_avx.c $(TFFT_DIR)/tinyfft_avx.h
	$(CC) -O3 -std=c99 -mavx -mfma -c -o $@ $<

$(TFFT_DIR)/libtinyfft_avx.a: $(TFFT_DIR)/tinyfft_avx.o
	$(AR) rcs $@ $<

.PHONY: tinyfft tinyfft-lib
tinyfft: $(TFFT_DIR)/libtinyfft_avx.a
tinyfft-lib: $(TINYFFT_LIB_ROOT)

sts: tinyfft-lib
	$(SRCMAKE) ../sts ${PASSDOWN_VARS}

sts_legacy_fft: tinyfft-lib ${SRC}/sts_legacy_fft
	$(SRCMAKE) ../sts_legacy_fft ${PASSDOWN_VARS}

${SRC}/sts: tinyfft-lib
	$(SRCMAKE) all ${PASSDOWN_VARS}

${SRC}/sts_legacy_fft: tinyfft-lib
	$(SRCMAKE) sts_legacy_fft ${PASSDOWN_VARS}

# utility rules
#
clean:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}
	rm -f sts sts_legacy_fft $(TFFT_DIR)/*.o $(TFFT_DIR)/*.a

clobber:
	$(SRCMAKE) $@ ${PASSDOWN_VARS}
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
