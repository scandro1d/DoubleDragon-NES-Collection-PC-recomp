// Double Dragon (1): true 16:9 extended view (see dd1_wide.c)
#pragma once
#include <stdbool.h>

void dd1_wide_attach(bool on);  // when a game starts: on for Double Dragon, off for the others
void dd1_wide_reset(void);      // after loading a state / rewinding: forget the built columns
