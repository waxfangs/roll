.RECIPEPREFIX = >
CC     ?= gcc
CFLAGS ?= -O2
CFLAGS += -Wall -std=gnu99
ifeq ($(shell uname -m),aarch64)
CFLAGS += -mcpu=cortex-a53
endif

SRC = main.c roll.c draw.c log.c
HDR = $(wildcard *.h)

roll: $(SRC) $(HDR)
> $(CC) $(CFLAGS) $(shell sdl2-config --cflags) -o $@ $(SRC) $(shell sdl2-config --libs) -lm

# the Brick Pro's own system: copy the Apps folder onto the SD card
trimui: roll
> rm -rf dist && mkdir -p dist/Apps/ROLL
> cp roll README.txt trimui/launch.sh trimui/config.json trimui/icon.png dist/Apps/ROLL/
> chmod +x dist/Apps/ROLL/roll dist/Apps/ROLL/launch.sh

# PC-only: what a random patch is made of (ranges, modes) checked without a screen or a synth
test: test/test_roll.c roll.c roll.h
> $(CC) $(CFLAGS) -g -fsanitize=address,undefined -o roll-test test/test_roll.c roll.c -lm
> ./roll-test

clean:
> rm -rf roll dist roll-test

.PHONY: trimui test clean
