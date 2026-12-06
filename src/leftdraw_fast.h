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

int leftdraw_fast_is_siege_select_ui(int act_valid, uint16_t act_st,
                                     uint16_t act_no, uint32_t st_flags);
uint64_t leftdraw_fast_eval_crouch_step_for_test(int ui_blocked, int drawn,
                                                 int in_crouch,
                                                 uint32_t raw_btn_mask,
                                                 uint32_t prev_act_mask,
                                                 const void *pad_cfg,
                                                 uint64_t *io_hold_hbg,
                                                 uint64_t *io_pulse_hbg,
                                                 uint32_t *out_act_mask);
uint64_t leftdraw_fast_bound_act_bits_for_test(const void *pad_cfg, int pad_btn);
uint64_t leftdraw_fast_eval_rb_aim_step_for_test(int in_field_hbg, int ui_blocked,
                                                 int drawn, int split, int dash_zr,
                                                 uint32_t raw_btn_mask,
                                                 uint32_t prev_act_mask,
                                                 const void *pad_cfg,
                                                 uint64_t *io_hold_hbg,
                                                 uint64_t *io_pulse_hbg,
                                                 int *out_native_r_stripped);

typedef struct FuncTapState {
    int armed;
    int btn;
    uint64_t press_ms;
    uint64_t pulse_until_frame;
} FuncTapState;

int leftdraw_func_tap_step(FuncTapState *st,
                           int allow_hunt_pad,
                           int tap_threshold_ms,
                           uint64_t now_ms,
                           uint64_t frame,
                           uint32_t raw_btn_mask,
                           uint32_t cap_edges,
                           uint32_t chord_used_btns,
                           const void *pad_cfg);

void leftdraw_fast_start(int enabled);
void leftdraw_fast_stop(void);
void leftdraw_fast_on_sdl_attack_a(int is_down);
