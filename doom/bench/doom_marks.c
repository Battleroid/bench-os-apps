// SPDX-License-Identifier: GPL-2.0-or-later
// The two ends of Doom's .data: linker.lf sorts the engine's data sections by name, and these two
// names sort first and last, so bench/doom_reset.c knows what to put back on a restart.
#include <stdint.h>
__attribute__((section(".data.!doom_first"), used)) volatile uint32_t doom_data_first = 0xD00DF125u;
__attribute__((section(".data.~doom_last"), used)) volatile uint32_t doom_data_last = 0xD00D1A57u;
