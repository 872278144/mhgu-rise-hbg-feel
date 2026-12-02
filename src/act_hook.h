#pragma once
// Suppress ACT_ATTACK_A (and optionally ACT_INTERACT / ACT_OPEN_TALK for
// gamepad draw) in the ActSnap for the frames of our own injected
// ACT_ATTACK_X, so the game sees a clean X (no X+A chord) while the physical
// fire button (= AttackA / Interact) is still down.  See leftdraw_fast.c.
#include <stdbool.h>
#include <stdint.h>

// Mirrors of runtime/actions.h (checked by tests/test_act_hook.c).
#define ACTHOOK_DODGE         0
#define ACTHOOK_DASH          1
#define ACTHOOK_ATTACK_X      2
#define ACTHOOK_ATTACK_A      3
#define ACTHOOK_ITEM_USE      4
#define ACTHOOK_CHORD_XA      5
#define ACTHOOK_MENU_CONFIRM  6
#define ACTHOOK_MENU_CANCEL   7
#define ACTHOOK_INTERACT      18
#define ACTHOOK_FIELD_L       19
#define ACTHOOK_FIELD_ZL      20
#define ACTHOOK_FIELD_ZR      21
#define ACTHOOK_CROSS_UP      22
#define ACTHOOK_CROSS_DOWN    23
#define ACTHOOK_CROSS_LEFT    24
#define ACTHOOK_CROSS_RIGHT   25
#define ACTHOOK_FIELD_L3      26
#define ACTHOOK_FIELD_R3      27
#define ACTHOOK_PAUSE         28
#define ACTHOOK_MAP           29
#define ACTHOOK_WEAPON_R      30
#define ACTHOOK_CROUCH        31
#define ACTHOOK_ITEMBAR_RIGHT 32
#define ACTHOOK_ITEMBAR_LEFT  33
#define ACTHOOK_TOWN_INTERACT 38
#define ACTHOOK_TOWN_CANCEL   39
#define ACTHOOK_ART1          54
#define ACTHOOK_ART2          55
#define ACTHOOK_ART3          56
#define ACTHOOK_OPEN_TALK     57
#define ACTHOOK_HBG_VAR       5
#define ACTHOOK_VARS          16

#define ACTHOOK_PAD_BASE   0x2000
#define ACTHOOK_PAD_LT     0x2040
#define ACTHOOK_PAD_RT     0x2041

#define ACTHOOK_STRIP_ATTACK_A (1ull << ACTHOOK_ATTACK_A)
#define ACTHOOK_STRIP_PAD_DRAW \
    ((1ull << ACTHOOK_ATTACK_A) | (1ull << ACTHOOK_INTERACT) | (1ull << ACTHOOK_OPEN_TALK))

// Mirror of ActHost in runtime/actions.h (checked by tests/test_act_hook.c).
typedef struct ActHookHost {
    void *user;
    bool (*held)(void *user, int code);
    int (*sw_sources)(void *user, int btn, int dev, int *codes, int max);
    uint64_t sw_word;
    uint64_t sw_script;
    bool suppress;
    bool dash_zr;
    uint64_t frame;
} ActHookHost;

typedef void (*ActHookSampleCb)(const ActHookHost *host, uint64_t *hold,
                                uint64_t *pulse, int nvars, uint64_t frame);

// Pure part: inside [from, until) clear strip_mask from every variant that has
// AttackX set.  Outside the window nothing is touched.  Returns how many
// variants were changed.
int acthook_filter_ex(uint64_t *hold, uint64_t *pulse, int nvars,
                      uint64_t frame, uint64_t from, uint64_t until,
                      uint64_t strip_mask);
int acthook_filter(uint64_t *hold, uint64_t *pulse, int nvars,
                   uint64_t frame, uint64_t from, uint64_t until);

// Install / remove the act_sample detour.  Install returns 1 on success and 0
// on any doubt (fail-closed: nothing is patched, behaviour is unchanged).
int acthook_install(volatile uint64_t *present_count);
void acthook_remove(void);
int acthook_installed(void);

// Open / close the suppression window (frames of g_present_count).
void acthook_window_ex(uint64_t from, uint64_t until, uint64_t strip_mask);
void acthook_window(uint64_t from, uint64_t until);
uint64_t acthook_suppressed_count(void);
void acthook_set_sample_cb(ActHookSampleCb cb);

int input_set_hook_install(void);
void input_set_hook_remove(void);
void acthook_set_pad_walk(int active, const char *btn_label, uint64_t frame);
