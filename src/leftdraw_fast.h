#pragma once
#include <stdint.h>

typedef enum LeftdrawPadAction {
    LEFTDRAW_PAD_NONE = 0,
    LEFTDRAW_PAD_DRAW = 1,
    LEFTDRAW_PAD_RELOAD = 2,
} LeftdrawPadAction;

int leftdraw_fast_should_inject_on_edge(int rising, int falling,
                                        int snapshot_valid, int drawn);
uint64_t leftdraw_fast_retry_frame(uint64_t injected_frame);
int leftdraw_fast_resolve_drawn(int live_valid, int live_drawn,
                                int *fallback_drawn, int in_field_hbg,
                                int draw_edge, int sheathe_edge,
                                int *out_from_fallback);
int leftdraw_fast_pad_action(int pad_a_rising, int suppressed,
                             int in_field_hbg, int ui_blocked,
                             int modifier_blocked, int drawn,
                             uint32_t target_category,
                             int ammo_cur, int ammo_max,
                             int siege_select, int already_reloading);

void leftdraw_fast_start(int enabled);
void leftdraw_fast_stop(void);
void leftdraw_fast_on_sdl_attack_a(int is_down);
