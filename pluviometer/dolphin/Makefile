DEVKITPRO ?= /opt/devkitpro
DEVKITPPC ?= $(DEVKITPRO)/devkitPPC
LIBOGC := $(DEVKITPRO)/libogc
CC := $(DEVKITPPC)/bin/powerpc-eabi-gcc
ELF2DOL := $(DEVKITPRO)/tools/bin/elf2dol

here := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))
root := $(abspath $(here)..)
build := $(here)build
scenes := $(shell find $(root)/tests -name '*.c' | sort)
cflags := -DGEKKO -mogc -mcpu=750 -meabi -mhard-float -O2 -I$(build) -I$(root)/include -I$(LIBOGC)/include

all: $(build)/pluviometer.dol

$(build):
	mkdir -p $(build)

$(build)/ogc_map.h: $(LIBOGC)/include/ogc/gx.h $(root)/tools/gen_ogc_map.py | $(build)
	python3 $(root)/tools/gen_ogc_map.py $< $@

$(build)/gxt_all.c: $(scenes) $(root)/tools/gen_all.sh | $(build)
	sh $(root)/tools/gen_all.sh $@ $(root)/tests

$(build)/pluviometer.elf: $(here)main.c $(build)/gxt_all.c $(build)/ogc_map.h $(scenes) $(wildcard $(root)/include/gxt/*.h)
	$(CC) $(cflags) $(here)main.c $(build)/gxt_all.c $(scenes) -L$(LIBOGC)/lib/cube -logc -lm -o $@

$(build)/pluviometer.dol: $(build)/pluviometer.elf
	$(ELF2DOL) $< $@

.PHONY: all
