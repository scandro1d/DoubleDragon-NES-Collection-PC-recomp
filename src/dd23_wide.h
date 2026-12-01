// Double Dragon II and III: true 16:9 extended view (see dd23_wide.c)
#pragma once
#include <stdbool.h>

void dd23_wide_attach(int game);  // when a game starts (its index; -1 when leaving): on for II and III
void dd23_wide_reset(void);       // after loading a state / rewinding: take the camera again
