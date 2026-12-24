# otherwise a bare make takes the first target in the file
.DEFAULT_GOAL := all

# all editions are built from the same object files
.NOTPARALLEL:

# PHASE=2 marks a test build with [P2] in $VER
PHASE =
ifneq ($(strip $(PHASE)),)
PHASE_DEF = -DMPEGA_PHASE=$(PHASE)
endif

CC_OPTS = -O2 -fomit-frame-pointer -fno-strict-aliasing -noixemul -nostartfiles $(CFLAGS)
# -Wundef: without config.h mad/fixed.h would silently get another mad_fixed_t
CPP_OPTS = -I./mad -Iinclude_aros -DHAVE_CONFIG_H -DNDEBUG -Wundef $(PHASE_DEF) $(FPM)
MAD_OPTS = -Wall -O2 -fomit-frame-pointer -fno-strict-aliasing $(CFLAGS)

PROGNAME = mpega.library
# each edition is linked here first
LINKED = $(PROGNAME).tmp

LIB_OBJ = src/library_init.o src/support.o src/wrap_mpega.o
MAD_OBJ = $(addprefix mad/,resample.o tag.o crc.o fixed.o bit.o timer.o stream.o frame.o synth.o layer12.o layer3.o huffman.o)

# the second copy of the decoder for the 68060, see mad/dsp060.h
MAD060_OBJ = mad/layer12_060.o mad/layer3_060.o mad/synth_060.o mad/resample_060.o
DSP060_OBJ = $(if $(findstring FPM_64BIT,$(FPM)),$(MAD060_OBJ))
CPU060 = -m68060 -mno-bitfield -DMPEGA_060INT -include mad/dsp060.h

%.o: %.c
	$(CC) $(CPP_OPTS) $(CC_OPTS) -c $< -o $@

# Do not remove -fno-defer-pop: gcc would clean up the arguments of SwapCall() only
# after the stack was swapped back, and move the stack pointer of the caller.
# tests/check_swap_cleanup.py looks for that in every library.
src/library_init.o: src/library_init.c
	$(CC) $(CPP_OPTS) $(CC_OPTS) -fno-defer-pop -c $< -o $@

all: $(PROGNAME)_020_all

# the bit reader is hot only in the Huffman decoder
mad/layer3.o: mad/layer3.c
	$(CC) $(CPP_OPTS) $(CC_OPTS) -DOPT_INLINE_BITS -c $< -o $@

# not used by MP3s, so small is better than fast
mad/layer12.o: mad/layer12.c
	$(CC) $(CPP_OPTS) $(CC_OPTS) -Os -c $< -o $@

$(MAD_OBJ): CC_OPTS = $(MAD_OPTS)

# without -m68020, or the assembler warns about the MMU
mad/%_060.o: mad/%.c
	$(CC) $(CPP_OPTS) $(filter-out -m68020,$(MAD_OPTS)) $(CPU060) -c $< -o $@

mad/layer3_060.o: CPU060 += -DOPT_INLINE_BITS
mad/layer12_060.o: CPU060 += -Os

$(LINKED): $(LIB_OBJ) $(MAD_OBJ) $(DSP060_OBJ)
	$(CC) -o $@ $^ $(CC_OPTS)

# The objects go first: after a build that stopped half way they may belong to
# another edition. Without $VER the library has lost its resident.
$(PROGNAME)_020_all: $(PROGNAME)_020_bugfix $(PROGNAME)_020_hifi $(PROGNAME)_020_hifi_forced

# $(1) the FPM flags, $(2) the output file, $(3) the CPU flags
define build_edition
	@case "$$(m68k-amigaos-gcc -dumpversion)" in 16|16.*) ;; \
	  *) echo "mpega.library is built with GCC 16 (README, Building), this is $$(m68k-amigaos-gcc -dumpversion)" >&2; exit 1;; esac
	-$(RM) $(LIB_OBJ) $(MAD_OBJ) $(MAD060_OBJ)
	$(MAKE) $(LINKED) "CC = m68k-amigaos-gcc" "CFLAGS = $(3)" "FPM = $(1)"
	m68k-amigaos-strip --strip-unneeded --remove-section .comment $(LINKED)
	grep -q '\$$VER: mpega.library' $(LINKED)
	python3 tests/check_swap_cleanup.py $(LINKED)
	$(if $(findstring FPM_64BIT,$(1)),python3 tests/check_060.py $(MAD060_OBJ))
	mv -f $(LINKED) $(2)
	-$(RM) $(LIB_OBJ) $(MAD_OBJ) $(MAD060_OBJ)
endef

$(PROGNAME)_020_bugfix:
	$(call build_edition,-DFPM_DEFAULT -DOPT_SPEED -DOPT_SSO,$(PROGNAME)-bugfix-only,-m68020)

$(PROGNAME)_020_hifi:
	$(call build_edition,-DFPM_64BIT -DOPT_ACCURACY,$(PROGNAME),-m68020)

$(PROGNAME)_020_hifi_forced:
	$(call build_edition,-DFPM_64BIT -DOPT_ACCURACY -DMPEGA_FORCE_HIFI,$(PROGNAME)-hifi-forced,-m68020)

clean:
	-$(RM) $(LIB_OBJ) $(MAD_OBJ) $(MAD060_OBJ)

# tests on the host, see tests/README.md
check:
	@bash tests/run.sh

check-asan:
	@bash tests/run.sh --asan

# the built libraries under vamos, run make first
check-m68k:
	@bash tests/check_m68k.sh

# rewrites tests/expected/
check-update:
	@bash tests/run.sh --update

fixtures:
	@bash tests/make_fixtures.sh

# speed on a real Amiga, see tests/bench/README.md
bench:
	m68k-amigaos-gcc -O2 -fomit-frame-pointer -noixemul -m68020 \
	    -Iinclude_aros -o mpegabench tests/bench/mpegabench.c
	m68k-amigaos-strip --strip-unneeded --remove-section .comment mpegabench
	@echo "built: mpegabench  (copy it to the Amiga together with a test MP3)"

.PHONY: all clean check check-asan check-update check-m68k fixtures bench \
        $(PROGNAME)_020_all $(PROGNAME)_020_bugfix $(PROGNAME)_020_hifi \
        $(PROGNAME)_020_hifi_forced

