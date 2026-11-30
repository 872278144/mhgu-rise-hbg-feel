#pragma once
// Suppress ACT_ATTACK_A in the ActSnap for the frames of our own injected
// ACT_ATTACK_X, so the game sees a clean X (no X+A chord) while the physical
// left button (= AttackA) is still down.  See leftdraw_fast.c.
#include <stdint.h>

// Mirrors of runtime/actions.h (checked by tests/test_act_hook.c).
#define ACTHOOK_ATTACK_X 2
#define ACTHOOK_ATTACK_A 3
#define ACTHOOK_VARS     16

// Pure part: inside [from, until) clear AttackA from every variant that has
// AttackX set.  Outside the window nothing is touched.  Returns how many
// variants were changed.
int acthook_filter(uint64_t *hold, uint64_t *pulse, int nvars,
                   uint64_t frame, uint64_t from, uint64_t until);

// Install / remove the act_sample detour.  Install returns 1 on success and 0
// on any doubt (fail-closed: nothing is patched, behaviour is unchanged).
int acthook_install(volatile uint64_t *present_count);
void acthook_remove(void);
int acthook_installed(void);

// Open / close the suppression window (frames of g_present_count).
void acthook_window(uint64_t from, uint64_t until);
uint64_t acthook_suppressed_count(void);
