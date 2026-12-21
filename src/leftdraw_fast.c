// In-module left-click & gamepad draw: reads live PL_DRAWN directly from guest
// memory (with a deterministic local fallback if guest pointers are temporarily
// unavailable) and injects ACT_ATTACK_X into the port on the physical/SDL/pad
// shoot-button edge.
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "leftdraw_fast.h"
#include "act_hook.h"
#include "keymap.h"
#include "pad_config.h"
#include "sym_resolve.h"

/* ---- Guest address space & runtime-resolved offsets ---- */
#define GUEST_BASE_U64 0x10000000000ull
#define G2H_PTR(a)     ((const void *)(uintptr_t)(GUEST_BASE_U64 + (uint64_t)(uint32_t)(a)))
#define G_LD8(a)       (*(const volatile uint8_t *)G2H_PTR(a))
#define G_LD16(a)      (*(const volatile uint16_t *)G2H_PTR(a))
#define G_LD32(a)      (*(const volatile uint32_t *)G2H_PTR(a))

#define G_SPLAYER_PTR  (g_riseaim_syms.players)
#define G_CONFIG_PTR   (g_riseaim_syms.game_ctx)
#define G_OPTIONS_PTR  (g_riseaim_syms.options)
#define OPT_MINUS_SWAP 0x43FBu
#define OPT_CTRL_TYPE  0x446Cu
#define OPT_DASH_ROLE  0x446Eu
#define OPT_RSTICK_ACT 0x446Fu
#define CAM_LOCK_SLOT  0x0A6Cu
#define CAM_MON1_AVAIL 0x0A8Cu
#define CAM_MON2_AVAIL 0x0A8Du
#define PL_FLAGS_4BC   0x04BCu
#define PL_DRAWN       0x114Cu
#define PL_BG_PTR      0x13C4u
#define PL_LOCAL_FLAG  0x13CCu
#define PL_ACT_ST      0x2506u
#define PL_ACT_NO      0x250Au
#define PL_ART_CUR_G   0x2758u
#define PL_ART_MAX_G   0x275Eu
#define PL_STATE_FLAGS 0x2770u
#define PL_TARGET      0x32B4u
#define PDATA_ART_ID   0x0240u
#define STATE_SIEGE_AMMO_SELECT 0x00100000u

typedef void (*fn_act_inject)(int id, unsigned frames, uint64_t now);
typedef const char *(*fn_input_view_context)(void);
typedef int (*fn_input_view_weapon)(void);
typedef bool (*fn_bool_void)(void);
typedef int (*fn_int_void)(void);
typedef uint64_t (*fn_u64_u64)(uint64_t);
typedef void (*fn_input_get)(uint64_t *buttons, int32_t *stick);

extern void riseaim_log(const char *fmt, ...);
#ifndef LEFTDRAW_TEST
extern int reload_wheel_try_pad_reload(const char *btn_label, uint64_t frame);
extern void reload_wheel_pad_ammo_step(int delta);
extern void reload_wheel_pad_item_step(int delta);
extern void reload_wheel_pad_trigger_art(int art_idx);
extern int reload_wheel_art_hook_active(void);
extern uint32_t aim_strafe_cached_cam(void);
extern int pad_menu_is_capturing(void);
extern void pad_menu_feed_capture(int pad_btn);
extern void pad_menu_feed_capture_mask(uint32_t raw_mask, uint32_t cap_edges);
#else
static int reload_wheel_try_pad_reload(const char *btn_label, uint64_t frame) {
    (void)btn_label;
    (void)frame;
    return 0;
}
static void reload_wheel_pad_ammo_step(int delta) { (void)delta; }
static void reload_wheel_pad_item_step(int delta) { (void)delta; }
static void reload_wheel_pad_trigger_art(int art_idx) { (void)art_idx; }
static int reload_wheel_art_hook_active(void) { return 0; }
static uint32_t aim_strafe_cached_cam(void) { return 0u; }
static int pad_menu_is_capturing(void) { return 0; }
static void pad_menu_feed_capture(int pad_btn) { (void)pad_btn; }
static void pad_menu_feed_capture_mask(uint32_t raw_mask, uint32_t cap_edges) {
    (void)raw_mask;
    (void)cap_edges;
}
#endif

static fn_act_inject p_act_inject;
static fn_input_view_context p_input_view_context;
static fn_input_view_weapon p_input_view_weapon;
static fn_bool_void p_hunt_menu_open;
static fn_bool_void p_menuptr_open;
static fn_bool_void p_chat_active;
static fn_bool_void p_mouse_free;
static fn_bool_void p_textinput_active;
static fn_bool_void p_overlay_menu_open;
static fn_bool_void p_act_art_keys;
static fn_bool_void p_act_split;
static fn_u64_u64 p_act_injected;
static fn_input_get p_input_get;
static volatile uint64_t *p_present_count;
static HANDLE g_fast_thread;
static volatile LONG g_fast_stop;
static volatile LONG g_fast_enabled;
static int g_hook_ok;               // act_sample detour installed (else: release-draw fallback)

static SRWLOCK g_draw_lock = SRWLOCK_INIT;
static uint64_t g_win_until;
static uint64_t g_win_logged;
static uint64_t g_last_inject;
static uint64_t g_last_click_log;
static uint64_t g_last_fallback_note;
static uint64_t g_retry_until;      // 注入后若状态没变成 drawn，在窗口内重试（冲刺/硬直会拒收）
static uint64_t g_retry_at_frame;
static uint64_t g_retry_strip_mask = ACTHOOK_STRIP_ATTACK_A;
static int g_retries;
static int g_retry_from_sdl;
static int g_release_armed;
static int g_fallback_drawn;
static uint32_t g_prev_capture_mask;
static uint32_t g_prev_pad_act_mask;
static uint32_t g_chord_latched_btns;
static uint64_t g_prev_pad_hold_added;
static uint64_t g_pad_last_shoot_log_ms;
static uint64_t g_pad_last_aim_log_ms;
static uint64_t g_pad_last_run_log_ms;
static uint64_t g_pad_last_nativer_log_ms;
static int g_crouch_pulse_mode; /* 0=idle, 1=entering, 2=exiting */
static uint64_t g_crouch_pulse_until;
static uint64_t g_sneak_pulse_until;
static int g_sneak_engaged;
static int g_sneak_inited;
static char g_sneak_last_btn[32];
static int g_prev_lock_engaged;
static int g_lock_inited;
static char g_lock_last_btn[32];
static int g_pad_draw_pending;
static uint64_t g_pad_draw_deadline;
static char g_pad_draw_btn[24];
static volatile LONG g_fast_work_active;
static int g_gate_state; /* 0=init 1=field 2=chat 3=town 4=menu 5=other_ui */
static int g_gate_taken_last = -1;
static int g_gate_sig_last = -1;
static long g_gate_cfg_gen = -1;
static long g_gate_opts_gen = -1;
static int g_prev_siege_sel_ui = -1;
static uint32_t g_prev_obs_act_mask;
static int g_art_synth_slot = -1;
static uint64_t g_art_synth_until;
static uint64_t g_art_synth_bits;
static int g_art_unequipped_logged;
static FuncTapState g_func_tap_state;
static RiseGateDiag g_gate_diag;
static RiseArtStatus g_art_status;

static void sync_fast_work_locked(void) {
    LONG active = (g_win_until || g_retry_until || g_pad_draw_pending || g_release_armed) ? 1L : 0L;
    InterlockedExchange(&g_fast_work_active, active);
}

// Inject a clean X: while the 8 frames run, strip_mask is stripped from the
// snapshot (act_hook.c), so a still-held fire button cannot make X+A.
static void inject_x_mask(uint64_t frame, uint64_t strip_mask) {
    if (g_hook_ok) {
        acthook_window_ex(frame, frame + 8, strip_mask);
        g_win_until = frame + 8;
        sync_fast_work_locked();
    }
    p_act_inject(ACTHOOK_ATTACK_X, 8, frame);
}

static void inject_x(uint64_t frame) {
    inject_x_mask(frame, ACTHOOK_STRIP_ATTACK_A);
}

static int foreground_is_this_process(void) {
    HWND window = GetForegroundWindow();
    DWORD process_id = 0;
    if (!window) return 0;
    GetWindowThreadProcessId(window, &process_id);
    return process_id == GetCurrentProcessId();
}

static int ui_blocks_pad_input_detail(int in_siege_sel, const char **out_detail) {
    if (p_chat_active && p_chat_active()) {
        if (out_detail) *out_detail = "chat";
        return 1;
    }
    if (p_textinput_active && p_textinput_active()) {
        if (out_detail) *out_detail = "textinput";
        return 1;
    }
    if (p_hunt_menu_open && p_hunt_menu_open()) {
        if (out_detail) *out_detail = "hunt_menu";
        return 1;
    }
    if (p_menuptr_open && p_menuptr_open()) {
        if (out_detail) *out_detail = "menuptr";
        return 1;
    }
    if (in_siege_sel) {
        if (out_detail) *out_detail = "siege_select";
        return 1;
    }
    if (out_detail) *out_detail = "none";
    return 0;
}

static int ui_blocks_pad_input(void) {
    return ui_blocks_pad_input_detail(0, NULL);
}

static int ui_blocks_hunt_input(void) {
    if (ui_blocks_pad_input()) return 1;
    if (p_mouse_free && p_mouse_free()) return 1;
    return 0;
}

typedef struct FastVqSlot {
    uintptr_t start;
    uintptr_t end;
    uint64_t expire_ms;
} FastVqSlot;

static _Thread_local struct {
    FastVqSlot slots[8];
    unsigned next;
} g_vq_cache;

static int guest_readable(uint32_t addr, size_t n) {
    if (!n || n > UINT32_MAX - addr) return 0;
    uintptr_t p = (uintptr_t)(GUEST_BASE_U64 + (uint64_t)addr);
    uintptr_t end = p + n;
    uint64_t now = GetTickCount64();
    for (unsigned i = 0; i < 8u; i++) {
        FastVqSlot s = g_vq_cache.slots[i];
        if (s.start <= p && end <= s.end && now < s.expire_ms) return 1;
    }
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery((const void *)p, &mbi, sizeof mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
    uintptr_t limit = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    if (end > limit) return 0;
    FastVqSlot *slot = &g_vq_cache.slots[g_vq_cache.next++ & 7u];
    slot->start = (uintptr_t)mbi.BaseAddress;
    slot->end = limit;
    slot->expire_ms = now + 500ull;
    return 1;
}

static int sane_guest(uint32_t a) {
    return a >= 0x08000000u && a < 0xF0000000u && (a & 3u) == 0u;
}

static int read_live_drawn(uint32_t *out_pl, int *out_drawn) {
    if (out_pl) *out_pl = 0;
    if (out_drawn) *out_drawn = 0;
#ifdef LEFTDRAW_TEST
    return 0;
#else
    if (!guest_readable(G_SPLAYER_PTR, 4) || !guest_readable(G_CONFIG_PTR, 4)) return 0;
    uint32_t sp = G_LD32(G_SPLAYER_PTR);
    uint32_t gc = G_LD32(G_CONFIG_PTR);
    if (!sane_guest(sp) || !sane_guest(gc)) return 0;
    if (!guest_readable(gc + 0x30u, 4)) return 0;
    uint32_t slot = G_LD32(gc + 0x30u);
    if (slot >= 4u) return 0;
    if (!guest_readable(sp + 0x1Cu + 4u * slot, 4)) return 0;
    uint32_t pl = G_LD32(sp + 0x1Cu + 4u * slot);
    if (!sane_guest(pl)) return 0;
    if (!guest_readable(pl + PL_DRAWN, 1) || !guest_readable(pl + PL_LOCAL_FLAG, 1)) return 0;
    if ((G_LD8(pl + PL_LOCAL_FLAG) & 1u) == 0u) return 0;
    if (out_pl) *out_pl = pl;
    if (out_drawn) *out_drawn = (G_LD8(pl + PL_DRAWN) != 0u) ? 1 : 0;
    return 1;
#endif
}

static int read_live_act(uint32_t pl, uint16_t *out_st, uint16_t *out_no,
                         uint32_t *out_flags) {
#ifdef LEFTDRAW_TEST
    (void)pl;
    if (out_st) *out_st = 0;
    if (out_no) *out_no = 0;
    if (out_flags) *out_flags = 0;
    return 0;
#else
    if (!sane_guest(pl) || !guest_readable(pl + PL_ACT_ST, 6) ||
        !guest_readable(pl + PL_STATE_FLAGS, 4)) {
        return 0;
    }
    if (out_st) *out_st = *(const volatile uint16_t *)G2H_PTR(pl + PL_ACT_ST);
    if (out_no) *out_no = *(const volatile uint16_t *)G2H_PTR(pl + PL_ACT_NO);
    if (out_flags) *out_flags = G_LD32(pl + PL_STATE_FLAGS);
    return 1;
#endif
}

int leftdraw_fast_is_siege_select_ui(int act_valid, uint16_t act_st,
                                     uint16_t act_no, uint32_t st_flags) {
    if (!act_valid) return 0;
    return ((st_flags & STATE_SIEGE_AMMO_SELECT) != 0u ||
            (act_st == 0x10u && (act_no == 0x59u || act_no == 0x1Au))) ? 1 : 0;
}

static int is_in_siege_sel_act(uint16_t st, uint16_t no, uint32_t flags) {
    return leftdraw_fast_is_siege_select_ui(1, st, no, flags);
}

static int is_clean_art_synth_act(uint16_t st, uint16_t no) {
    if (st == 1u && (no == 0x00u || no == 0x2Du || no == 0x2Eu || no == 0x114u)) return 1;
    if (st == 2u && (no <= 0x03u || no == 0x10u)) return 1;
    return 0;
}

static int is_busy_art_act(uint16_t st, uint16_t no, uint32_t flags4bc) {
    if ((flags4bc & 0x2020u) != 0u) return 1;
    if (st == 0u || st >= 0x100u) return 1;
    if (st == 1u && (no == 0x06u || (no >= 0x40u && no < 0x100u))) return 1;
    return 0;
}

static int read_live_arts(uint32_t pl, uint16_t art_id[3], int16_t cur_g[3], int16_t max_g[3],
                          uint32_t *out_flags4bc) {
    for (int k = 0; k < 3; k++) {
        art_id[k] = 0u;
        cur_g[k] = 0;
        max_g[k] = 0;
    }
    if (out_flags4bc) *out_flags4bc = 0u;
#ifdef LEFTDRAW_TEST
    (void)pl;
    return 0;
#else
    if (!sane_guest(pl) || !guest_readable(pl + PL_BG_PTR, 4) ||
        !guest_readable(pl + PL_ART_CUR_G, 12)) {
        return 0;
    }
    uint32_t pdata = G_LD32(pl + PL_BG_PTR);
    if (!sane_guest(pdata) || !guest_readable(pdata + PDATA_ART_ID, 6)) {
        return 0;
    }
    for (int k = 0; k < 3; k++) {
        art_id[k] = G_LD16(pdata + PDATA_ART_ID + 2u * (uint32_t)k);
        cur_g[k] = (int16_t)G_LD16(pl + PL_ART_CUR_G + 2u * (uint32_t)k);
        max_g[k] = (int16_t)G_LD16(pl + PL_ART_MAX_G + 2u * (uint32_t)k);
    }
    if (out_flags4bc && guest_readable(pl + PL_FLAGS_4BC, 4)) {
        *out_flags4bc = G_LD32(pl + PL_FLAGS_4BC);
    }
    return 1;
#endif
}

static int is_in_crouch_fire_act(uint16_t st, uint16_t no, uint32_t flags) {
    if (is_in_siege_sel_act(st, no, flags)) return 1;
    return st == 0x10u && (no == 0x5Bu || no == 0x62u || no == 0x63u || no == 0x64u ||
                           no == 0x1Cu || no == 0x1Du || no == 0x1Eu || no == 0x21u);
}

static int is_sheathed_sneak_act(uint16_t st, uint16_t no) {
    /* MHGU sheathed crouch/sneak: 1:0x17 (23) crouch-down, 1:0x18 (24) crouch-idle,
     * 2:0x07 (7) crouch-walk (1:0x19 (25) is stand-up -> disengaged). */
    if (st == 1u && (no == 0x17u || no == 0x18u)) {
        return 1;
    }
    if (st == 2u && (no == 0x07u || no == 0x08u)) {
        return 1;
    }
    return 0;
}

static void format_pad_btn_pair(PadButton btn, PadButton mod, char *buf, size_t sz) {
    if (!buf || !sz) return;
    PadConfig cfg;
    pad_config_get(&cfg);
    pad_config_format_pair_ui(&cfg, btn, mod, buf, sz);
}

#define ACT_BIT(id) (1ull << (id))

int leftdraw_fast_should_inject_on_edge(int rising, int falling,
                                        int snapshot_valid, int drawn) {
    return !rising && falling && snapshot_valid && !drawn;
}

uint64_t leftdraw_fast_retry_frame(uint64_t injected_frame) {
    return injected_frame + 9;
}

int leftdraw_fast_resolve_drawn(int live_valid, int live_drawn,
                                int *fallback_drawn, int in_field_hbg,
                                int draw_edge, int sheathe_edge,
                                int *out_from_fallback) {
    int fb = fallback_drawn ? (*fallback_drawn != 0) : 0;
    if (!in_field_hbg) fb = 0;
    if (live_valid) {
        int d = (live_drawn != 0);
        if (fallback_drawn) *fallback_drawn = d;
        if (out_from_fallback) *out_from_fallback = 0;
        return d;
    }
    if (in_field_hbg) {
        if (sheathe_edge) fb = 0;
        if (draw_edge) fb = 1;
    }
    if (fallback_drawn) *fallback_drawn = fb;
    if (out_from_fallback) *out_from_fallback = 1;
    return fb;
}

int leftdraw_fast_pad_action(int pad_a_rising, int suppressed,
                             int in_field_hbg, int ui_blocked,
                             int modifier_blocked, int drawn,
                             uint32_t target_category,
                             int ammo_cur, int ammo_max,
                             int siege_select, int already_reloading) {
    if (!pad_a_rising || suppressed || !in_field_hbg || ui_blocked || modifier_blocked) {
        return LEFTDRAW_PAD_NONE;
    }
    if (!drawn) {
        return target_category == 0u ? LEFTDRAW_PAD_DRAW : LEFTDRAW_PAD_NONE;
    }
    if (siege_select || already_reloading || ammo_max <= 0 || ammo_cur > 0) {
        return LEFTDRAW_PAD_NONE;
    }
    return LEFTDRAW_PAD_RELOAD;
}

static void stamp_frame0_attack_x(uint64_t *hold, uint64_t *pulse, int nvars) {
    for (int v = 0; v < nvars; v++) {
        hold[v] |= (1ull << ACTHOOK_ATTACK_X);
        pulse[v] |= (1ull << ACTHOOK_ATTACK_X);
    }
}

static int pad_btn_is_held(const ActHookHost *host, PadButton btn) {
    if (!host || btn <= PAD_BTN_NONE || btn >= PAD_BTN_PHYS_COUNT) return 0;
    int code = pad_button_to_act_code(btn);
    if (code && host->held && host->held(host->user, code)) return 1;
    if (btn == PAD_BTN_LT && ((host->sw_script >> 8) & 1ull)) return 1;
    if (btn == PAD_BTN_RT && ((host->sw_script >> 9) & 1ull)) return 1;
    return 0;
}

static int is_single_btn_bound(const PadConfig *cfg, PadAction act, PadButton btn) {
    if (!cfg || act < 0 || act >= PAD_ACT_COUNT ||
        btn <= PAD_BTN_NONE || btn >= PAD_BTN_PHYS_COUNT) {
        return 0;
    }
    for (int s = 0; s < 2; s++) {
        if (cfg->keys[act][s] == btn && cfg->combo[act][s] == PAD_BTN_NONE) {
            return 1;
        }
    }
    return 0;
}

/* Binding-derived action bit map: pad_run NEVER carries ACTHOOK_WEAPON_R. */
static uint64_t pad_action_act_bits(PadAction a) {
    switch (a) {
    case PAD_ACT_AIM:      return ACT_BIT(ACTHOOK_WEAPON_R);
    case PAD_ACT_RUN:      return ACT_BIT(ACTHOOK_DASH);
    case PAD_ACT_SHOOT:    return ACT_BIT(ACTHOOK_ATTACK_A);
    case PAD_ACT_SHEATHE:  return ACT_BIT(ACTHOOK_ITEM_USE);
    case PAD_ACT_RELOAD:   return ACT_BIT(ACTHOOK_ATTACK_X);
    case PAD_ACT_DODGE:    return ACT_BIT(ACTHOOK_DODGE);
    case PAD_ACT_INTERACT: return ACT_BIT(ACTHOOK_INTERACT) | ACT_BIT(ACTHOOK_OPEN_TALK);
    case PAD_ACT_CROUCH:   return ACT_BIT(ACTHOOK_CROUCH);
    case PAD_ACT_LOCK:     return ACT_BIT(ACTHOOK_FIELD_R3);
    case PAD_ACT_SNEAK:    return ACT_BIT(ACTHOOK_FIELD_L3);
    case PAD_ACT_FUNC:     return ACT_BIT(ACTHOOK_FIELD_L);
    case PAD_ACT_CHAT:     return ACT_BIT(ACTHOOK_FIELD_ZR);
    default:               return 0ull;
    }
}

static uint64_t pad_bound_act_bits_for_btn(const PadConfig *cfg, PadButton btn) {
    if (!cfg || btn <= PAD_BTN_NONE || btn >= PAD_BTN_PHYS_COUNT) return 0ull;
    uint64_t bits = 0ull;
    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        if (is_single_btn_bound(cfg, (PadAction)a, btn)) {
            bits |= pad_action_act_bits((PadAction)a);
        }
    }
    return bits;
}

static uint64_t tier0_hunt_bits_for_btn(const ActHookHost *host, const PadConfig *cfg, PadButton btn) {
    /* 1. Derive bits from what actions this physical button is bound to in cfg. */
    uint64_t bits = pad_bound_act_bits_for_btn(cfg, btn);

    /* 2. Also include the physical Switch button's non-aim Tier-0 leak bits so bound
     *    buttons never double-trigger native actions (WEAPON_R is NEVER hardcoded on
     *    RB or RT — it is derived exclusively from PAD_ACT_AIM or stripped via native_R). */
    switch (btn) {
    case PAD_BTN_A:
    case PAD_BTN_B:
    case PAD_BTN_X:
    case PAD_BTN_Y:
        bits |= ACT_BIT(ACTHOOK_ATTACK_A) | ACT_BIT(ACTHOOK_INTERACT) |
                ACT_BIT(ACTHOOK_OPEN_TALK) | ACT_BIT(ACTHOOK_DODGE) |
                ACT_BIT(ACTHOOK_CROUCH) | ACT_BIT(ACTHOOK_ATTACK_X) |
                ACT_BIT(ACTHOOK_ITEM_USE) | ACT_BIT(ACTHOOK_CHORD_XA) |
                ACT_BIT(ACTHOOK_ITEMBAR_RIGHT) | ACT_BIT(ACTHOOK_ITEMBAR_LEFT);
        break;
    case PAD_BTN_LB:
        bits |= ACT_BIT(ACTHOOK_FIELD_L);
        break;
    case PAD_BTN_RB:
        bits |= (host && host->dash_zr) ? ACT_BIT(ACTHOOK_FIELD_ZR) : ACT_BIT(ACTHOOK_DASH);
        break;
    case PAD_BTN_LT:
        bits |= ACT_BIT(ACTHOOK_FIELD_ZL);
        break;
    case PAD_BTN_RT:
        bits |= (host && host->dash_zr) ? ACT_BIT(ACTHOOK_DASH) : ACT_BIT(ACTHOOK_FIELD_ZR);
        break;
    case PAD_BTN_L3:
        bits |= ACT_BIT(ACTHOOK_FIELD_L3);
        break;
    case PAD_BTN_R3:
        bits |= ACT_BIT(ACTHOOK_FIELD_R3);
        break;
    case PAD_BTN_DPAD_UP:
        bits |= ACT_BIT(ACTHOOK_CROSS_UP);
        break;
    case PAD_BTN_DPAD_DOWN:
        bits |= ACT_BIT(ACTHOOK_CROSS_DOWN);
        break;
    case PAD_BTN_DPAD_LEFT:
        bits |= ACT_BIT(ACTHOOK_CROSS_LEFT);
        break;
    case PAD_BTN_DPAD_RIGHT:
        bits |= ACT_BIT(ACTHOOK_CROSS_RIGHT);
        break;
    default:
        break;
    }
    return bits;
}

static uint64_t collect_kbm_keep_mask(const ActHookHost *host, uint64_t frame, uint64_t pending) {
    uint64_t keep = p_act_injected ? p_act_injected(frame) : 0ull;
    uint64_t need = pending & ~keep;
    if (!need) return keep;
    int split = p_act_split ? (p_act_split() ? 1 : 0) : 1;
    uint64_t weap_bits = ACT_BIT(ACTHOOK_WEAPON_R) | (split ? 0ull : ACT_BIT(ACTHOOK_DASH));
    if ((need & ACT_BIT(ACTHOOK_ATTACK_X)) && keymap_is_down(KM_ATTACK_X)) keep |= ACT_BIT(ACTHOOK_ATTACK_X);
    if ((need & (ACT_BIT(ACTHOOK_ATTACK_A) | ACT_BIT(ACTHOOK_INTERACT))) && keymap_is_down(KM_ATTACK_A))
        keep |= ACT_BIT(ACTHOOK_ATTACK_A) | ACT_BIT(ACTHOOK_INTERACT);
    if ((need & ACT_BIT(ACTHOOK_CHORD_XA)) && keymap_is_down(KM_CHORD_XA)) keep |= ACT_BIT(ACTHOOK_CHORD_XA);
    if ((need & weap_bits) && keymap_is_down(KM_WEAPON_R)) keep |= weap_bits;
    if ((need & ACT_BIT(ACTHOOK_ITEM_USE)) && keymap_is_down(KM_ITEM_USE)) keep |= ACT_BIT(ACTHOOK_ITEM_USE);
    if ((need & (ACT_BIT(ACTHOOK_INTERACT) | ACT_BIT(ACTHOOK_OPEN_TALK))) && keymap_is_down(KM_INTERACT))
        keep |= ACT_BIT(ACTHOOK_INTERACT) | ACT_BIT(ACTHOOK_OPEN_TALK);
    if ((need & ACT_BIT(ACTHOOK_DASH)) && keymap_is_down(KM_DASH)) keep |= ACT_BIT(ACTHOOK_DASH);
    if ((need & ACT_BIT(ACTHOOK_DODGE)) && keymap_is_down(KM_DODGE)) keep |= ACT_BIT(ACTHOOK_DODGE);
    if ((need & ACT_BIT(ACTHOOK_CROUCH)) && keymap_is_down(KM_CROUCH)) keep |= ACT_BIT(ACTHOOK_CROUCH);
    if ((need & ACT_BIT(ACTHOOK_FIELD_L)) && keymap_is_down(KM_FIELD_L)) keep |= ACT_BIT(ACTHOOK_FIELD_L);
    if ((need & ACT_BIT(ACTHOOK_FIELD_ZL)) && keymap_is_down(KM_FIELD_ZL)) keep |= ACT_BIT(ACTHOOK_FIELD_ZL);
    if ((need & ACT_BIT(ACTHOOK_FIELD_ZR)) && keymap_is_down(KM_FIELD_ZR)) keep |= ACT_BIT(ACTHOOK_FIELD_ZR);

    need = pending & ~keep;
    if (need && host && host->sw_sources && host->held) {
        static const struct { int sw; int act; } kbm_extra[] = {
            {4, ACTHOOK_FIELD_L3},
            {5, ACTHOOK_FIELD_R3},
            {12, ACTHOOK_CROSS_LEFT},
            {13, ACTHOOK_CROSS_UP},
            {14, ACTHOOK_CROSS_RIGHT},
            {15, ACTHOOK_CROSS_DOWN},
        };
        for (size_t i = 0; i < sizeof kbm_extra / sizeof kbm_extra[0]; i++) {
            if ((need & ACT_BIT(kbm_extra[i].act)) == 0ull) continue;
            int codes[8];
            int n = host->sw_sources(host->user, kbm_extra[i].sw, 1, codes, 8);
            for (int j = 0; j < n && j < 8; j++) {
                if (host->held(host->user, codes[j])) {
                    keep |= ACT_BIT(kbm_extra[i].act);
                    break;
                }
            }
        }
    }
    return keep;
}

static void eval_pad_actions(const ActHookHost *host, const PadConfig *cfg,
                             uint32_t raw_btn_mask, int cur_drawn,
                             uint32_t *io_latched_btns,
                             uint32_t *out_act_mask,
                             PadButton out_act_btn[PAD_ACT_COUNT],
                             PadButton out_act_mod[PAD_ACT_COUNT],
                             uint64_t *out_strip_t0,
                             uint32_t *out_chord_used_btns) {
    uint32_t act_mask = 0u;
    uint32_t chord_used_btns = 0u;
    uint64_t strip_t0 = 0ull;
    uint32_t latched = io_latched_btns ? (*io_latched_btns & raw_btn_mask) : 0u;

    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        out_act_btn[a] = PAD_BTN_NONE;
        out_act_mod[a] = PAD_BTN_NONE;
    }

    /* Always strip native Tier-0 bits for held Function modifier key (default LB -> FieldL)
       so holding LB never opens the native item bar or snaps the camera. */
    for (int s = 0; s < 2; s++) {
        PadButton fb = cfg->keys[PAD_ACT_FUNC][s];
        if (fb > PAD_BTN_NONE && fb < PAD_BTN_PHYS_COUNT && ((raw_btn_mask >> fb) & 1u)) {
            strip_t0 |= tier0_hunt_bits_for_btn(host, cfg, fb);
        }
    }

    /* Pass 1: evaluate 2-key chords (modifier + trigger) with priority over single-button actions */
    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        if (a == PAD_ACT_FUNC) continue;
        if (a == PAD_ACT_CROUCH && !cur_drawn) continue;
        if (a == PAD_ACT_SNEAK && cur_drawn) continue;
        if (a == PAD_ACT_INTERACT && cur_drawn) continue;
        for (int s = 0; s < 2; s++) {
            PadButton b = cfg->keys[a][s];
            PadButton m = cfg->combo[a][s];
            if (b <= PAD_BTN_NONE || b >= PAD_BTN_PHYS_COUNT || m == PAD_BTN_NONE) continue;
            if (((raw_btn_mask >> b) & 1u) == 0u) continue;
            PadButton pm = PAD_BTN_NONE;
            if (m == PAD_BTN_FUNC) {
                for (int fs = 0; fs < 2; fs++) {
                    PadButton fb = cfg->keys[PAD_ACT_FUNC][fs];
                    if (fb > PAD_BTN_NONE && fb < PAD_BTN_PHYS_COUNT && fb != b &&
                        ((raw_btn_mask >> fb) & 1u)) {
                        pm = fb;
                        break;
                    }
                }
            } else if (m < PAD_BTN_PHYS_COUNT && m != b && ((raw_btn_mask >> m) & 1u)) {
                pm = m;
            }
            if (pm != PAD_BTN_NONE) {
                act_mask |= (1u << a);
                if (out_act_btn[a] == PAD_BTN_NONE) {
                    out_act_btn[a] = b;
                    out_act_mod[a] = m;
                }
                strip_t0 |= tier0_hunt_bits_for_btn(host, cfg, b);
                strip_t0 |= tier0_hunt_bits_for_btn(host, cfg, pm);
                chord_used_btns |= (1u << b) | (1u << pm);
                latched |= (1u << b);
            }
        }
    }

    /* Pass 2: evaluate single-button bindings (suppressed if button consumed/latched by an active chord).
       IMPORTANT: check !state_ok BEFORE adding strip_t0 so an inactive sheathed-only binding
       (e.g. pad_interact=B while drawn with pad_crouch=Y+B) never strips B! */
    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        if (a == PAD_ACT_FUNC) continue;
        int state_ok = 1;
        if (a == PAD_ACT_CROUCH && !cur_drawn) state_ok = 0;
        if (a == PAD_ACT_SNEAK && cur_drawn) state_ok = 0;
        if (a == PAD_ACT_INTERACT && cur_drawn) state_ok = 0;
        if (!state_ok) continue;
        for (int s = 0; s < 2; s++) {
            PadButton b = cfg->keys[a][s];
            PadButton m = cfg->combo[a][s];
            if (b <= PAD_BTN_NONE || b >= PAD_BTN_PHYS_COUNT || m != PAD_BTN_NONE) continue;
            if (((raw_btn_mask >> b) & 1u) == 0u) continue;
            strip_t0 |= tier0_hunt_bits_for_btn(host, cfg, b);
            if ((((chord_used_btns | latched) >> b) & 1u) != 0u) continue;
            if ((act_mask >> a) & 1u) continue;
            act_mask |= (1u << a);
            out_act_btn[a] = b;
            out_act_mod[a] = PAD_BTN_NONE;
        }
    }

    if (io_latched_btns) *io_latched_btns = latched;
    if (out_act_mask) *out_act_mask = act_mask;
    if (out_strip_t0) *out_strip_t0 = strip_t0;
    if (out_chord_used_btns) *out_chord_used_btns = chord_used_btns;
}

int leftdraw_func_tap_step(FuncTapState *st,
                           int allow_hunt_pad,
                           int tap_threshold_ms,
                           uint64_t now_ms,
                           uint64_t frame,
                           uint32_t raw_btn_mask,
                           uint32_t cap_edges,
                           uint32_t chord_used_btns,
                           const void *pad_cfg) {
    if (!st) return 0;
    const PadConfig *cfg = (const PadConfig *)pad_cfg;
    if (!allow_hunt_pad || !cfg || !cfg->enabled || tap_threshold_ms <= 0) {
        memset(st, 0, sizeof *st);
        return 0;
    }

    if (st->armed) {
        uint32_t fb_bit = (st->btn > PAD_BTN_NONE && st->btn < PAD_BTN_PHYS_COUNT)
                              ? (1u << st->btn) : 0u;
        uint64_t held_ms = (now_ms >= st->press_ms) ? (now_ms - st->press_ms) : 0ull;
        if (!fb_bit ||
            held_ms > (uint64_t)tap_threshold_ms ||
            (chord_used_btns & fb_bit) != 0u ||
            (cap_edges & ~fb_bit) != 0u) {
            st->armed = 0;
            st->btn = 0;
            return 0;
        }
        if ((raw_btn_mask & fb_bit) == 0u) {
            st->armed = 0;
            st->pulse_until_frame = frame + 2ull;
            return 1;
        }
        return 0;
    }

    for (int s = 0; s < 2; s++) {
        PadButton fb = cfg->keys[PAD_ACT_FUNC][s];
        if (fb > PAD_BTN_NONE && fb < PAD_BTN_PHYS_COUNT) {
            uint32_t fb_bit = 1u << fb;
            if ((cap_edges & fb_bit) != 0u &&
                (chord_used_btns & fb_bit) == 0u &&
                (cap_edges & ~fb_bit) == 0u) {
                st->armed = 1;
                st->btn = (int)fb;
                st->press_ms = now_ms;
                break;
            }
        }
    }
    return 0;
}

uint64_t leftdraw_fast_eval_crouch_step_for_test(int ui_blocked, int drawn,
                                                 int in_crouch,
                                                 uint32_t raw_btn_mask,
                                                 uint32_t prev_act_mask,
                                                 const void *pad_cfg,
                                                 uint64_t *io_hold_hbg,
                                                 uint64_t *io_pulse_hbg,
                                                 uint32_t *out_act_mask) {
    if (out_act_mask) *out_act_mask = 0u;
    if (ui_blocked || !pad_cfg) {
        return 0ull;
    }
    const PadConfig *cfg = (const PadConfig *)pad_cfg;
    uint32_t act_mask = 0u;
    uint32_t latched = 0u;
    PadButton act_btn[PAD_ACT_COUNT];
    PadButton act_mod[PAD_ACT_COUNT];
    uint64_t strip_t0 = 0ull;
    eval_pad_actions(NULL, cfg, raw_btn_mask, drawn ? 1 : 0, &latched,
                     &act_mask, act_btn, act_mod, &strip_t0, NULL);
    if (out_act_mask) *out_act_mask = act_mask;

    if (io_hold_hbg) *io_hold_hbg &= ~strip_t0;
    if (io_pulse_hbg) *io_pulse_hbg &= ~strip_t0;

    uint32_t act_rising = act_mask & ~prev_act_mask;
    uint64_t added = 0ull;
    if ((act_rising >> PAD_ACT_CROUCH) & 1u) {
        added |= in_crouch ? ACT_BIT(ACTHOOK_DODGE) : ACT_BIT(ACTHOOK_CHORD_XA);
    }
    if ((act_mask >> PAD_ACT_SNEAK) & 1u) {
        added |= ACT_BIT(ACTHOOK_CROUCH);
    }
    if ((act_mask >> PAD_ACT_INTERACT) & 1u) {
        added |= ACT_BIT(ACTHOOK_INTERACT) | ACT_BIT(ACTHOOK_OPEN_TALK);
    }
    if (io_hold_hbg) *io_hold_hbg |= added;
    if (io_pulse_hbg) *io_pulse_hbg |= added;
    return added;
}

uint64_t leftdraw_fast_bound_act_bits_for_test(const void *pad_cfg, int pad_btn) {
    if (!pad_cfg) return 0ull;
    return pad_bound_act_bits_for_btn((const PadConfig *)pad_cfg, (PadButton)pad_btn);
}

uint64_t leftdraw_fast_eval_rb_aim_step_for_test(int in_field_hbg, int ui_blocked,
                                                 int drawn, int split, int dash_zr,
                                                 uint32_t raw_btn_mask,
                                                 uint32_t prev_act_mask,
                                                 const void *pad_cfg,
                                                 uint64_t *io_hold_hbg,
                                                 uint64_t *io_pulse_hbg,
                                                 int *out_native_r_stripped) {
    if (out_native_r_stripped) *out_native_r_stripped = 0;
    if (!in_field_hbg || ui_blocked || !pad_cfg) {
        return 0ull;
    }
    const PadConfig *cfg = (const PadConfig *)pad_cfg;
    ActHookHost fake_host;
    memset(&fake_host, 0, sizeof fake_host);
    fake_host.dash_zr = dash_zr ? true : false;

    uint32_t act_mask = 0u;
    uint32_t latched = 0u;
    PadButton act_btn[PAD_ACT_COUNT];
    PadButton act_mod[PAD_ACT_COUNT];
    uint64_t strip_t0 = 0ull;
    eval_pad_actions(&fake_host, cfg, raw_btn_mask, drawn ? 1 : 0, &latched,
                     &act_mask, act_btn, act_mod, &strip_t0, NULL);
    (void)prev_act_mask;

    PadButton native_r_btn = dash_zr ? PAD_BTN_RT : PAD_BTN_RB;
    int aim_on_native_r = is_single_btn_bound(cfg, PAD_ACT_AIM, native_r_btn);
    if (!aim_on_native_r) {
        strip_t0 |= ACT_BIT(ACTHOOK_WEAPON_R);
        if (!is_single_btn_bound(cfg, PAD_ACT_RUN, native_r_btn) &&
            !is_single_btn_bound(cfg, PAD_ACT_SHOOT, native_r_btn)) {
            strip_t0 |= ACT_BIT(ACTHOOK_DASH);
        }
        if (out_native_r_stripped) *out_native_r_stripped = 1;
    }
    if (dash_zr && !is_single_btn_bound(cfg, PAD_ACT_AIM, PAD_BTN_RB) &&
        !is_single_btn_bound(cfg, PAD_ACT_CHAT, PAD_BTN_RB)) {
        strip_t0 |= ACT_BIT(ACTHOOK_FIELD_ZR);
    }

    if (io_hold_hbg) *io_hold_hbg &= ~strip_t0;
    if (io_pulse_hbg) *io_pulse_hbg &= ~strip_t0;

    uint64_t added = 0ull;
    if ((act_mask >> PAD_ACT_AIM) & 1u) {
        if (split) {
            added |= ACT_BIT(ACTHOOK_WEAPON_R);
        } else if (drawn) {
            added |= ACT_BIT(ACTHOOK_DASH);
        }
    }
    if ((act_mask >> PAD_ACT_RUN) & 1u) {
        if (!drawn) {
            added |= ACT_BIT(ACTHOOK_DASH);
        }
    }
    if (io_hold_hbg) *io_hold_hbg |= added;
    if (io_pulse_hbg) *io_pulse_hbg |= added;
    return added;
}

static void on_act_sample_pad(const ActHookHost *host, uint64_t *hold,
                              uint64_t *pulse, int nvars, uint64_t frame) {
    if (sym_guest_state() != 1 || !InterlockedCompareExchange(&g_fast_enabled, 0, 0) || !host || !hold || !pulse) {
        return;
    }

    uint32_t raw_btn_mask = 0;
    for (int b = 1; b < PAD_BTN_PHYS_COUNT; b++) {
        if (pad_btn_is_held(host, (PadButton)b)) {
            raw_btn_mask |= (1u << b);
        }
    }
    uint32_t cap_edges = raw_btn_mask & ~g_prev_capture_mask;
    g_prev_capture_mask = raw_btn_mask;

    if (pad_menu_is_capturing()) {
        pad_menu_feed_capture_mask(raw_btn_mask, cap_edges);
        g_prev_pad_act_mask = 0;
        g_prev_obs_act_mask = 0;
        g_chord_latched_btns = 0;
        g_prev_pad_hold_added = 0;
        g_crouch_pulse_mode = 0;
        g_sneak_pulse_until = 0;
        g_art_synth_until = 0;
        memset(&g_func_tap_state, 0, sizeof g_func_tap_state);
        return;
    }

    static _Thread_local PadConfig s_cached_cfg;
    static _Thread_local long s_cached_cfg_gen = -1;
    long cfg_gen = pad_config_generation();
    if (cfg_gen != s_cached_cfg_gen) {
        pad_config_get(&s_cached_cfg);
        s_cached_cfg_gen = cfg_gen;
    }
    const PadConfig *cfg_p = &s_cached_cfg;
    if (!cfg_p->enabled) {
        g_prev_pad_act_mask = 0;
        g_prev_obs_act_mask = 0;
        g_chord_latched_btns = 0;
        g_prev_pad_hold_added = 0;
        g_crouch_pulse_mode = 0;
        g_sneak_pulse_until = 0;
        g_art_synth_until = 0;
        memset(&g_func_tap_state, 0, sizeof g_func_tap_state);
        return;
    }

    const char *context = p_input_view_context ? p_input_view_context() : NULL;
    int weapon = p_input_view_weapon ? p_input_view_weapon() : -99;
    int is_town = (context && strcmp(context, "TOWN") == 0);
    int is_field = (context && strcmp(context, "FIELD") == 0);
    int in_field_hbg = (is_field && weapon == 4);
    int chat_now = ((p_chat_active && p_chat_active()) ||
                    (p_textinput_active && p_textinput_active())) ? 1 : 0;

    uint32_t pl = 0;
    int live_drawn = 0;
    int live_valid = in_field_hbg ? read_live_drawn(&pl, &live_drawn) : 0;
    int cur_drawn = live_valid ? (live_drawn != 0) : 0;
    if (!live_valid && in_field_hbg) {
        AcquireSRWLockShared(&g_draw_lock);
        cur_drawn = g_fallback_drawn;
        ReleaseSRWLockShared(&g_draw_lock);
    }

    uint16_t act_st = 0, act_no = 0;
    uint32_t st_flags = 0;
    int act_valid = (live_valid && read_live_act(pl, &act_st, &act_no, &st_flags));
    int in_siege_sel = leftdraw_fast_is_siege_select_ui(act_valid, act_st, act_no, st_flags);
    int in_crouch = act_valid ? is_in_crouch_fire_act(act_st, act_no, st_flags) : 0;
    int in_sneak = (act_valid && !cur_drawn) ? is_sheathed_sneak_act(act_st, act_no) : 0;

    if (in_field_hbg && in_siege_sel != g_prev_siege_sel_ui) {
        if (g_prev_siege_sel_ui >= 0 || in_siege_sel) {
            riseaim_log("[riseaim/pad] siege_select_ui=%d act=%x:%02x flags=0x%08x (B passthrough=%d) frame=%llu\n",
                        in_siege_sel, (unsigned)act_st, (unsigned)act_no, st_flags,
                        in_siege_sel, (unsigned long long)frame);
        }
        g_prev_siege_sel_ui = in_siege_sel;
        if (in_siege_sel) {
            g_crouch_pulse_mode = 0;
            g_gate_diag.siege_sel_blocks++;
        }
    } else if (!in_field_hbg) {
        g_prev_siege_sel_ui = -1;
        g_art_unequipped_logged = 0;
    }

    /* Poll equipped Hunter Arts & gauges for diagnostics and menu notice */
    uint16_t art_ids[3] = {0, 0, 0};
    int16_t art_cur[3] = {0, 0, 0};
    int16_t art_max[3] = {0, 0, 0};
    uint32_t pl_flags4bc = 0;
    int arts_valid = (in_field_hbg && live_valid &&
                      read_live_arts(pl, art_ids, art_cur, art_max, &pl_flags4bc));
    if (arts_valid) {
        int any_eq = (art_ids[0] != 0u || art_ids[1] != 0u || art_ids[2] != 0u) ? 1 : 0;
        int changed = (!g_art_status.valid || g_art_status.any_equipped != any_eq ||
                       memcmp(g_art_status.art_id, art_ids, sizeof art_ids) != 0 ||
                       memcmp(g_art_status.cur_gauge, art_cur, sizeof art_cur) != 0 ||
                       memcmp(g_art_status.max_gauge, art_max, sizeof art_max) != 0);
        if (changed) {
            g_art_status.valid = 1;
            g_art_status.any_equipped = any_eq;
            memcpy(g_art_status.art_id, art_ids, sizeof art_ids);
            memcpy(g_art_status.cur_gauge, art_cur, sizeof art_cur);
            memcpy(g_art_status.max_gauge, art_max, sizeof art_max);
            pad_diag_update_art(&g_art_status);
        }
        if (!any_eq && !g_art_unequipped_logged) {
            g_art_unequipped_logged = 1;
            riseaim_log("[riseaim/art] 未检测到已装备的狩技 (slots=0,0,0)\n");
        }
    }

    const char *ui_detail = "none";
    int ui_blocked = ui_blocks_pad_input_detail(in_siege_sel, &ui_detail);
    int typing_now = (p_textinput_active && p_textinput_active()) ? 1 : 0;
    int sup = host->suppress ? 1 : 0;
    /* In MHGURecomp host_input.c: act_update(..., overlay_menu_open() || (textinput_active() && !chat_active())).
       overlay_menu_open is not always PE-exported, so infer overlay=1 whenever suppress=1 && !textinput_active. */
    int overlay = p_overlay_menu_open ? (p_overlay_menu_open() ? 1 : 0)
                                      : ((sup && !typing_now) ? 1 : 0);
    int port_sup = (sup && !overlay) ? 1 : 0;

    /* Strict gating: ONLY active in FIELD (quest map) holding HBG when not in chat/menu/UI/overlay.
       Outside quests (TOWN / Hub / MENU) and during chat/text input, ZERO bits are touched. */
    if (chat_now) {
        if (g_gate_state != 2) {
            int fg = foreground_is_this_process() ? 1 : 0;
            g_gate_state = 2;
            g_gate_taken_last = 0;
            g_gate_sig_last = -1;
            riseaim_log("[riseaim/own] gated chat=1 taken=0\n");
            g_gate_diag.valid = 1;
            snprintf(g_gate_diag.ctx, sizeof g_gate_diag.ctx, "%s", context ? context : "CHAT");
            g_gate_diag.weapon = weapon;
            g_gate_diag.ui = 1;
            g_gate_diag.suppress = sup;
            g_gate_diag.fg = fg;
            g_gate_diag.overlay = overlay;
            g_gate_diag.port = port_sup;
            g_gate_diag.nvars = nvars;
            g_gate_diag.taken = 0;
            snprintf(g_gate_diag.detail, sizeof g_gate_diag.detail, "%s", ui_detail);
            snprintf(g_gate_diag.last_gate_reason, sizeof g_gate_diag.last_gate_reason, "chat=1");
            pad_diag_update_gate(&g_gate_diag);
        }
        g_prev_pad_act_mask = 0;
        g_prev_obs_act_mask = 0;
        g_chord_latched_btns = 0;
        g_prev_pad_hold_added = 0;
        g_crouch_pulse_mode = 0;
        g_sneak_pulse_until = 0;
        g_art_synth_until = 0;
        memset(&g_func_tap_state, 0, sizeof g_func_tap_state);
        return;
    }

    int gated = (sup || !in_field_hbg || ui_blocked || nvars <= ACTHOOK_HBG_VAR);
    if (gated) {
        /* Observe LB/RB combos & Hunter Arts even while suppressed/gated in FIELD+HBG
           (read-only recognition + diagnostic log; ZERO hold/pulse/guest writes!). */
        if (in_field_hbg && raw_btn_mask != 0u) {
            uint32_t obs_mask = 0u;
            PadButton obs_btn[PAD_ACT_COUNT], obs_mod[PAD_ACT_COUNT];
            uint64_t obs_strip = 0ull;
            uint32_t obs_latch = 0u;
            eval_pad_actions(host, cfg_p, raw_btn_mask, cur_drawn, &obs_latch,
                             &obs_mask, obs_btn, obs_mod, &obs_strip, NULL);
            uint32_t obs_rising = obs_mask & ~g_prev_obs_act_mask;
            g_prev_obs_act_mask = obs_mask;
            for (int a = PAD_ACT_AMMO_UP; a <= PAD_ACT_ART3; a++) {
                if ((obs_rising >> a) & 1u) {
                    int fg = foreground_is_this_process() ? 1 : 0;
                    char bstr[32];
                    format_pad_btn_pair(obs_btn[a], obs_mod[a], bstr, sizeof bstr);
                    riseaim_log("[riseaim/pad] obs_while_gated action=%s btn=%s suppress=%d fg=%d overlay=%d ui=%d detail=%s frame=%llu\n",
                                pad_action_ini_key((PadAction)a), bstr,
                                sup, fg, overlay, ui_blocked, ui_detail,
                                (unsigned long long)frame);
                }
            }
        } else {
            g_prev_obs_act_mask = 0u;
        }

        int next_gate = is_town ? 3 : (!is_field ? 4 : 5);
        int sig = (next_gate << 16) | ((ui_blocked & 1) << 12) | ((sup & 1) << 11) |
                  ((overlay & 1) << 10) | ((port_sup & 1) << 9) |
                  ((in_siege_sel & 1) << 8) | ((weapon + 16) & 0xFF);
        if (g_gate_state != next_gate || g_gate_sig_last != sig) {
            int fg = foreground_is_this_process() ? 1 : 0;
            int was_sup = g_gate_diag.suppress;
            int was_ov = g_gate_diag.overlay;
            g_gate_state = next_gate;
            g_gate_taken_last = 0;
            g_gate_sig_last = sig;
            if (is_field && sup && !was_sup) g_gate_diag.suppress_transitions++;
            if (is_field && overlay && !was_ov) g_gate_diag.overlay_suppress_transitions++;
            if (is_town) {
                riseaim_log("[riseaim/own] gated ctx=TOWN taken=0\n");
                snprintf(g_gate_diag.last_gate_reason, sizeof g_gate_diag.last_gate_reason, "ctx=TOWN");
            } else if (!is_field) {
                riseaim_log("[riseaim/own] gated ctx=%s taken=0\n", context ? context : "MENU");
                snprintf(g_gate_diag.last_gate_reason, sizeof g_gate_diag.last_gate_reason,
                         "ctx=%s", context ? context : "MENU");
            } else {
                riseaim_log("[riseaim/own] gated ctx=FIELD ui=%d weapon=%d suppress=%d fg=%d overlay=%d port=%d nvars=%d need>%d detail=%s taken=0\n",
                            ui_blocked, weapon, sup, fg, overlay, port_sup,
                            nvars, ACTHOOK_HBG_VAR, ui_detail);
                snprintf(g_gate_diag.last_gate_reason, sizeof g_gate_diag.last_gate_reason,
                         "ctx=FIELD ui=%d(%s) weapon=%d suppress=%d fg=%d overlay=%d port=%d nvars=%d",
                         ui_blocked, ui_detail, weapon, sup, fg, overlay, port_sup, nvars);
            }
            g_gate_diag.valid = 1;
            snprintf(g_gate_diag.ctx, sizeof g_gate_diag.ctx, "%s", context ? context : "MENU");
            g_gate_diag.weapon = weapon;
            g_gate_diag.ui = ui_blocked;
            g_gate_diag.suppress = sup;
            g_gate_diag.fg = fg;
            g_gate_diag.overlay = overlay;
            g_gate_diag.port = port_sup;
            g_gate_diag.nvars = nvars;
            g_gate_diag.taken = 0;
            snprintf(g_gate_diag.detail, sizeof g_gate_diag.detail, "%s", ui_detail);
            pad_diag_update_gate(&g_gate_diag);
        }
        g_prev_pad_act_mask = 0;
        g_chord_latched_btns = 0;
        g_prev_pad_hold_added = 0;
        g_crouch_pulse_mode = 0;
        g_sneak_pulse_until = 0;
        g_art_synth_until = 0;
        g_sneak_inited = 0;
        g_lock_inited = 0;
        memset(&g_func_tap_state, 0, sizeof g_func_tap_state);
        return;
    }

    {
        long opts_gen = pad_gameopts_generation();
        if (g_gate_state != 1 || cfg_gen != g_gate_cfg_gen || opts_gen != g_gate_opts_gen) {
            RiseOwnership own_gate;
            RiseGameOpts opts_gate;
            pad_gameopts_get(&opts_gate);
            pad_eval_ownership(cfg_p, &opts_gate, &own_gate, 0);
            g_gate_cfg_gen = cfg_gen;
            g_gate_opts_gen = opts_gen;
            if (g_gate_state != 1 || g_gate_taken_last != own_gate.taken_count) {
                int fg = foreground_is_this_process() ? 1 : 0;
                g_gate_state = 1;
                g_gate_taken_last = own_gate.taken_count;
                g_gate_sig_last = 1;
                riseaim_log("[riseaim/own] gated ctx=FIELD ui=0 weapon=%d suppress=0 fg=%d overlay=0 port=0 nvars=%d need>%d taken=%d\n",
                            weapon, fg, nvars, ACTHOOK_HBG_VAR, own_gate.taken_count);
                g_gate_diag.valid = 1;
                snprintf(g_gate_diag.ctx, sizeof g_gate_diag.ctx, "FIELD");
                g_gate_diag.weapon = weapon;
                g_gate_diag.ui = 0;
                g_gate_diag.suppress = 0;
                g_gate_diag.fg = fg;
                g_gate_diag.overlay = 0;
                g_gate_diag.port = 0;
                g_gate_diag.nvars = nvars;
                g_gate_diag.taken = own_gate.taken_count;
                snprintf(g_gate_diag.detail, sizeof g_gate_diag.detail, "active");
                pad_diag_update_gate(&g_gate_diag);
            }
        }
    }

    uint32_t act_mask = 0;
    PadButton act_btn[PAD_ACT_COUNT];
    PadButton act_mod[PAD_ACT_COUNT];
    uint64_t strip_t0 = 0;
    uint32_t chord_used_btns = 0;

    eval_pad_actions(host, cfg_p, raw_btn_mask, cur_drawn, &g_chord_latched_btns,
                     &act_mask, act_btn, act_mod, &strip_t0, &chord_used_btns);
    g_prev_obs_act_mask = act_mask;

    uint32_t act_rising = act_mask & ~g_prev_pad_act_mask;
    g_prev_pad_act_mask = act_mask;

    /* Native R strip in FIELD+HBG: whenever pad_aim is NOT bound to the native R-role
     * button (RB normally, RT when dash_zr=1), unconditionally mask off native WEAPON_R
     * (and unbound native DASH) so RB/RT never leaks HBG aim. */
    PadButton native_r_btn = (host && host->dash_zr) ? PAD_BTN_RT : PAD_BTN_RB;
    int aim_on_native_r = is_single_btn_bound(cfg_p, PAD_ACT_AIM, native_r_btn);
    int aim_on_rb = is_single_btn_bound(cfg_p, PAD_ACT_AIM, PAD_BTN_RB);
    if (!aim_on_native_r) {
        strip_t0 |= ACT_BIT(ACTHOOK_WEAPON_R);
        if (!is_single_btn_bound(cfg_p, PAD_ACT_RUN, native_r_btn) &&
            !is_single_btn_bound(cfg_p, PAD_ACT_SHOOT, native_r_btn)) {
            strip_t0 |= ACT_BIT(ACTHOOK_DASH);
        }
    }
    if (host && host->dash_zr && !aim_on_rb && !is_single_btn_bound(cfg_p, PAD_ACT_CHAT, PAD_BTN_RB)) {
        strip_t0 |= ACT_BIT(ACTHOOK_FIELD_ZR);
    }

    /* Strip leaked Tier-0 gamepad bits for bound buttons & native R while preserving 100% of KBM & act_inject */
    if (strip_t0) {
        uint64_t pending = strip_t0 & (hold[ACTHOOK_HBG_VAR] | pulse[ACTHOOK_HBG_VAR] | hold[0] | pulse[0]);
        if (pending) {
            uint64_t keep = collect_kbm_keep_mask(host, frame, pending);
            uint64_t clr = pending & ~keep;
            if (clr) {
                hold[ACTHOOK_HBG_VAR] &= ~clr;
                pulse[ACTHOOK_HBG_VAR] &= ~clr;
                hold[0] &= ~clr;
                pulse[0] &= ~clr;
            }
        }
    }

    int split = p_act_split ? (p_act_split() ? 1 : 0) : 1;
    uint64_t added = 0;
    uint64_t tick = GetTickCount64();

    /* 0. FUNC (default LB) short tap <= pad_func_tap_ms -> native L camera reset / monster snap */
    {
        int prev_armed = g_func_tap_state.armed;
        int prev_btn = g_func_tap_state.btn;
        uint64_t prev_press_ms = g_func_tap_state.press_ms;
        int tap_fired = leftdraw_func_tap_step(&g_func_tap_state, 1, cfg_p->func_tap_ms,
                                               tick, frame, raw_btn_mask, cap_edges,
                                               chord_used_btns, cfg_p);
        if (tap_fired) {
            uint64_t held_ms = (tick >= prev_press_ms) ? (tick - prev_press_ms) : 0ull;
            char bstr[32];
            format_pad_btn_pair((PadButton)prev_btn, PAD_BTN_NONE, bstr, sizeof bstr);
            riseaim_log("[riseaim/pad] action=func_tap_l btn=%s held_ms=%llu thr_ms=%d bit=%s frame=%llu\n",
                        bstr, (unsigned long long)held_ms, cfg_p->func_tap_ms,
                        (host && host->dash_zr) ? "FIELD_ZL" : "FIELD_L",
                        (unsigned long long)frame);
        } else if (prev_armed && !g_func_tap_state.armed) {
            uint64_t held_ms = (tick >= prev_press_ms) ? (tick - prev_press_ms) : 0ull;
            const char *why = (held_ms > (uint64_t)cfg_p->func_tap_ms) ? "hold_timeout" : "combo";
            char bstr[32];
            format_pad_btn_pair((PadButton)prev_btn, PAD_BTN_NONE, bstr, sizeof bstr);
            riseaim_log("[riseaim/pad] func_tap_cancel reason=%s btn=%s held_ms=%llu thr_ms=%d frame=%llu\n",
                        why, bstr, (unsigned long long)held_ms, cfg_p->func_tap_ms,
                        (unsigned long long)frame);
        }
        if (frame < g_func_tap_state.pulse_until_frame) {
            added |= (host && host->dash_zr) ? ACT_BIT(ACTHOOK_FIELD_ZL) : ACT_BIT(ACTHOOK_FIELD_L);
        }
    }

    if (((!aim_on_rb && ((cap_edges >> PAD_BTN_RB) & 1u)) ||
         (!aim_on_native_r && ((cap_edges >> native_r_btn) & 1u))) &&
        (!g_pad_last_nativer_log_ms || tick - g_pad_last_nativer_log_ms >= 150ull)) {
        char aim_desc[32];
        pad_config_format_pair_ui(cfg_p, cfg_p->keys[PAD_ACT_AIM][0], cfg_p->combo[PAD_ACT_AIM][0],
                                  aim_desc, sizeof aim_desc);
        g_pad_last_nativer_log_ms = tick;
        riseaim_log("[riseaim/pad] native_R=stripped (aim bound to %s) frame=%llu\n",
                    aim_desc, (unsigned long long)frame);
    }

    /* 1. Aim */
    if ((act_mask >> PAD_ACT_AIM) & 1u) {
        if (split) {
            added |= ACT_BIT(ACTHOOK_WEAPON_R);
        } else if (cur_drawn) {
            added |= ACT_BIT(ACTHOOK_DASH);
        }
        if (((act_rising >> PAD_ACT_AIM) & 1u) &&
            (!g_pad_last_aim_log_ms || tick - g_pad_last_aim_log_ms >= 150ull)) {
            char bstr[32];
            format_pad_btn_pair(act_btn[PAD_ACT_AIM], act_mod[PAD_ACT_AIM], bstr, sizeof bstr);
            g_pad_last_aim_log_ms = tick;
            riseaim_log("[riseaim/pad] action=aim btn=%s frame=%llu\n",
                        bstr, (unsigned long long)frame);
        }
    }

    /* 2. Run (RB; coexists with RB+X/Y/B Hunter Art chords).
     * Never carries ACTHOOK_WEAPON_R; when HBG is drawn (cur_drawn=1) MHGU has no R-sprint
     * and emitting ACTHOOK_DASH would enter HBG aim/scope under SplitDashWeaponR=0 or Type 3. */
    if ((act_mask >> PAD_ACT_RUN) & 1u) {
        if (!cur_drawn) {
            added |= ACT_BIT(ACTHOOK_DASH);
        }
        if (((act_rising >> PAD_ACT_RUN) & 1u) &&
            (!g_pad_last_run_log_ms || tick - g_pad_last_run_log_ms >= 150ull)) {
            char bstr[32];
            format_pad_btn_pair(act_btn[PAD_ACT_RUN], act_mod[PAD_ACT_RUN], bstr, sizeof bstr);
            g_pad_last_run_log_ms = tick;
            riseaim_log("[riseaim/pad] action=run btn=%s frame=%llu\n",
                        bstr, (unsigned long long)frame);
        }
    }

    /* 3. Sheathe (X) */
    if ((act_mask >> PAD_ACT_SHEATHE) & 1u) {
        added |= ACT_BIT(ACTHOOK_ITEM_USE);
        if ((act_rising >> PAD_ACT_SHEATHE) & 1u) {
            char bstr[32];
            format_pad_btn_pair(act_btn[PAD_ACT_SHEATHE], act_mod[PAD_ACT_SHEATHE], bstr, sizeof bstr);
            riseaim_log("[riseaim/pad] action=sheathe btn=%s frame=%llu\n",
                        bstr, (unsigned long long)frame);
        }
    }

    /* 4. Reload (Y) */
    if ((act_mask >> PAD_ACT_RELOAD) & 1u) {
        added |= ACT_BIT(ACTHOOK_ATTACK_X);
        if ((act_rising >> PAD_ACT_RELOAD) & 1u) {
            char bstr[32];
            format_pad_btn_pair(act_btn[PAD_ACT_RELOAD], act_mod[PAD_ACT_RELOAD], bstr, sizeof bstr);
            riseaim_log("[riseaim/pad] action=reload btn=%s frame=%llu\n",
                        bstr, (unsigned long long)frame);
        }
    }

    /* 5. Dodge (A) */
    if ((act_mask >> PAD_ACT_DODGE) & 1u) {
        added |= ACT_BIT(ACTHOOK_DODGE);
        if ((act_rising >> PAD_ACT_DODGE) & 1u) {
            char bstr[32];
            format_pad_btn_pair(act_btn[PAD_ACT_DODGE], act_mod[PAD_ACT_DODGE], bstr, sizeof bstr);
            riseaim_log("[riseaim/pad] action=dodge btn=%s frame=%llu\n",
                        bstr, (unsigned long long)frame);
        }
    }

    /* 6. Interact / Confirm (B while sheathed) */
    if ((act_mask >> PAD_ACT_INTERACT) & 1u) {
        added |= ACT_BIT(ACTHOOK_INTERACT) | ACT_BIT(ACTHOOK_OPEN_TALK);
        if ((act_rising >> PAD_ACT_INTERACT) & 1u) {
            char bstr[32];
            format_pad_btn_pair(act_btn[PAD_ACT_INTERACT], act_mod[PAD_ACT_INTERACT], bstr, sizeof bstr);
            riseaim_log("[riseaim/pad] action=interact btn=%s frame=%llu\n",
                        bstr, (unsigned long long)frame);
        }
    }

    /* 7. Crouch Fire toggle (B while drawn HBG) */
    if ((act_rising >> PAD_ACT_CROUCH) & 1u) {
        char cbtn[32];
        format_pad_btn_pair(act_btn[PAD_ACT_CROUCH], act_mod[PAD_ACT_CROUCH], cbtn, sizeof cbtn);
        g_crouch_pulse_mode = in_crouch ? 2 : 1;
        g_crouch_pulse_until = frame + 8ull;
        riseaim_log("[riseaim/pad] action=crouch_%s btn=%s act=%u:%02x frame=%llu\n",
                    in_crouch ? "exit" : "enter", cbtn,
                    (unsigned)act_st, (unsigned)act_no, (unsigned long long)frame);
    }
    if (g_crouch_pulse_mode != 0) {
        if ((g_crouch_pulse_mode == 1 && in_crouch) ||
            (g_crouch_pulse_mode == 2 && !in_crouch) ||
            frame >= g_crouch_pulse_until) {
            g_crouch_pulse_mode = 0;
        } else if (g_crouch_pulse_mode == 2) {
            added |= ACT_BIT(ACTHOOK_DODGE);
        } else {
            added |= ACT_BIT(ACTHOOK_CHORD_XA);
        }
    }

    /* 8. Sheathed Sneak / Crouch posture (L3 while sheathed) */
    if ((act_rising >> PAD_ACT_SNEAK) & 1u) {
        int allow_sneak = 1;
        if (p_input_get && !in_sneak) {
            uint64_t sbtns = 0;
            int32_t stick[4] = {0, 0, 0, 0};
            p_input_get(&sbtns, stick);
            int64_t mag2 = (int64_t)stick[0] * stick[0] + (int64_t)stick[1] * stick[1];
            if (mag2 >= 15800ll * 15800ll) allow_sneak = 0;
        }
        format_pad_btn_pair(act_btn[PAD_ACT_SNEAK], act_mod[PAD_ACT_SNEAK],
                            g_sneak_last_btn, sizeof g_sneak_last_btn);
        if (allow_sneak) {
            g_sneak_pulse_until = frame + 6ull;
            riseaim_log("[riseaim/pad] action=sneak_tap btn=%s act=%x:%02x frame=%llu\n",
                        g_sneak_last_btn, (unsigned)act_st, (unsigned)act_no,
                        (unsigned long long)frame);
        }
    }
    if (g_sneak_pulse_until) {
        if (cur_drawn || frame >= g_sneak_pulse_until) {
            g_sneak_pulse_until = 0;
        } else {
            added |= ACT_BIT(ACTHOOK_CROUCH);
        }
    }
    if (act_valid) {
        if (!g_sneak_inited) {
            g_sneak_inited = 1;
            g_sneak_engaged = in_sneak;
        } else if (in_sneak != g_sneak_engaged) {
            g_sneak_engaged = in_sneak;
            char sbtn[32];
            if (g_sneak_last_btn[0]) {
                snprintf(sbtn, sizeof sbtn, "%s", g_sneak_last_btn);
            } else {
                pad_config_format_pair_ui(cfg_p, cfg_p->keys[PAD_ACT_SNEAK][0],
                                          cfg_p->combo[PAD_ACT_SNEAK][0], sbtn, sizeof sbtn);
            }
            riseaim_log("[riseaim/pad] sneak=%s engaged=%d act=%x:%02x frame=%llu\n",
                        sbtn, in_sneak, (unsigned)act_st, (unsigned)act_no,
                        (unsigned long long)frame);
        }
    }

    /* 9. Target Camera Lock (R3 -> works identically across Control Types 1/2/3/4) */
    if ((act_mask >> PAD_ACT_LOCK) & 1u) {
        uint8_t ctrl_type = 0, dash_role = 0, rstick_act = 0, minus_swap = 0;
#ifndef LEFTDRAW_TEST
        if (guest_readable(G_OPTIONS_PTR, 4)) {
            uint32_t opt = G_LD32(G_OPTIONS_PTR);
            if (sane_guest(opt) && guest_readable(opt + OPT_CTRL_TYPE, 4)) {
                ctrl_type = G_LD8(opt + OPT_CTRL_TYPE);
                dash_role = G_LD8(opt + OPT_DASH_ROLE);
                rstick_act = G_LD8(opt + OPT_RSTICK_ACT);
                if (guest_readable(opt + OPT_MINUS_SWAP, 1)) {
                    minus_swap = G_LD8(opt + OPT_MINUS_SWAP);
                }
            }
        }
#endif
        if (ctrl_type == 0u) {
            added |= ACT_BIT(dash_role ? ACTHOOK_FIELD_L : ACTHOOK_FIELD_ZL);
        } else if (ctrl_type == 1u) {
            /* Type 2 (0x2209d4 -> 0x85fa7c): Target Cam is D-Pad Down when rstick_act==0 */
            added |= ACT_BIT(rstick_act == 0u ? ACTHOOK_CROSS_DOWN : ACTHOOK_FIELD_R3);
        } else if (ctrl_type == 2u) {
            /* Type 3 (0x220a18): Target Cam is native R3 */
            added |= ACT_BIT(ACTHOOK_FIELD_R3);
        } else {
            /* Type 4 (0x220a38 -> 0x85f8a0): Target Cam is Minus/Plus */
            added |= ACT_BIT(minus_swap ? ACTHOOK_PAUSE : ACTHOOK_MAP);
        }
        if ((act_rising >> PAD_ACT_LOCK) & 1u) {
            format_pad_btn_pair(act_btn[PAD_ACT_LOCK], act_mod[PAD_ACT_LOCK],
                                g_lock_last_btn, sizeof g_lock_last_btn);
        }
    }
#ifndef LEFTDRAW_TEST
    {
        uint32_t cam = aim_strafe_cached_cam();
        if (sane_guest(cam) && guest_readable(cam + CAM_LOCK_SLOT, 4)) {
            uint32_t slot = G_LD32(cam + CAM_LOCK_SLOT);
            int eng = (slot != 0u) ? 1 : 0;
            if (!g_lock_inited) {
                g_lock_inited = 1;
                g_prev_lock_engaged = eng;
            } else if (eng != g_prev_lock_engaged) {
                g_prev_lock_engaged = eng;
                char lbtn[32];
                if (g_lock_last_btn[0]) {
                    snprintf(lbtn, sizeof lbtn, "%s", g_lock_last_btn);
                } else {
                    pad_config_format_pair_ui(cfg_p, cfg_p->keys[PAD_ACT_LOCK][0],
                                              cfg_p->combo[PAD_ACT_LOCK][0], lbtn, sizeof lbtn);
                }
                riseaim_log("[riseaim/lock] engaged=%d btn=%s slot=%u frame=%llu\n",
                            eng, lbtn, (unsigned)slot, (unsigned long long)frame);
            } else if (((act_rising >> PAD_ACT_LOCK) & 1u) &&
                       guest_readable(cam + CAM_MON1_AVAIL, 2) &&
                       G_LD8(cam + CAM_MON1_AVAIL) == 0u &&
                       G_LD8(cam + CAM_MON2_AVAIL) == 0u) {
                riseaim_log("[riseaim/lock] engaged=0 reason=no_monster btn=%s frame=%llu\n",
                            g_lock_last_btn[0] ? g_lock_last_btn : "R3",
                            (unsigned long long)frame);
            }
        }
    }
#endif

    /* 10. Ammo Up/Down & Item Left/Right (default FUNC+Y/A & FUNC+X/B) */
    if ((act_rising >> PAD_ACT_AMMO_UP) & 1u) {
        char bstr[32];
        format_pad_btn_pair(act_btn[PAD_ACT_AMMO_UP], act_mod[PAD_ACT_AMMO_UP], bstr, sizeof bstr);
        reload_wheel_pad_ammo_step(-1);
        riseaim_log("[riseaim/pad] action=ammo_up btn=%s delta=-1 frame=%llu\n",
                    bstr, (unsigned long long)frame);
    }
    if ((act_rising >> PAD_ACT_AMMO_DOWN) & 1u) {
        char bstr[32];
        format_pad_btn_pair(act_btn[PAD_ACT_AMMO_DOWN], act_mod[PAD_ACT_AMMO_DOWN], bstr, sizeof bstr);
        reload_wheel_pad_ammo_step(1);
        riseaim_log("[riseaim/pad] action=ammo_down btn=%s delta=+1 frame=%llu\n",
                    bstr, (unsigned long long)frame);
    }
    if ((act_rising >> PAD_ACT_ITEM_LEFT) & 1u) {
        char bstr[32];
        format_pad_btn_pair(act_btn[PAD_ACT_ITEM_LEFT], act_mod[PAD_ACT_ITEM_LEFT], bstr, sizeof bstr);
        reload_wheel_pad_item_step(-1);
        riseaim_log("[riseaim/pad] action=item_left btn=%s delta=-1 frame=%llu\n",
                    bstr, (unsigned long long)frame);
    }
    if ((act_rising >> PAD_ACT_ITEM_RIGHT) & 1u) {
        char bstr[32];
        format_pad_btn_pair(act_btn[PAD_ACT_ITEM_RIGHT], act_mod[PAD_ACT_ITEM_RIGHT], bstr, sizeof bstr);
        reload_wheel_pad_item_step(1);
        riseaim_log("[riseaim/pad] action=item_right btn=%s delta=+1 frame=%llu\n",
                    bstr, (unsigned long long)frame);
    }

    /* 11. Hunter Arts 1 / 2 / 3 (default RB+X / RB+Y / RB+B) — Native delivery (art_delivery=native) */
    for (int k = 0; k < 3; k++) {
        PadAction aa = (PadAction)(PAD_ACT_ART1 + k);
        if ((act_rising >> aa) & 1u) {
            char bstr[32];
            format_pad_btn_pair(act_btn[aa], act_mod[aa], bstr, sizeof bstr);
            riseaim_log("[riseaim/pad] action=art%d btn=%s art=%d frame=%llu\n",
                        k + 1, bstr, k + 1, (unsigned long long)frame);

            if (arts_valid) {
                if (art_ids[k] == 0u || art_max[k] <= 0) {
                    riseaim_log("[riseaim/art] skip art%d btn=%s reason=unequipped (未检测到已装备的狩技) frame=%llu\n",
                                k + 1, bstr, (unsigned long long)frame);
                    continue;
                }
                if (art_cur[k] < art_max[k]) {
                    riseaim_log("[riseaim/art] skip art%d btn=%s reason=cooldown cur=%d max=%d frame=%llu\n",
                                k + 1, bstr, (int)art_cur[k], (int)art_max[k],
                                (unsigned long long)frame);
                    continue;
                }
                if (act_valid && is_busy_art_act(act_st, act_no, pl_flags4bc)) {
                    riseaim_log("[riseaim/art] skip art%d btn=%s reason=state_busy act=%x:%02x flags4bc=0x%x frame=%llu\n",
                                k + 1, bstr, (unsigned)act_st, (unsigned)act_no,
                                pl_flags4bc, (unsigned long long)frame);
                    continue;
                }
            }

            uint8_t ctrl_type = 0, rstick_act = 0;
#ifndef LEFTDRAW_TEST
            if (guest_readable(G_OPTIONS_PTR, 4)) {
                uint32_t opt = G_LD32(G_OPTIONS_PTR);
                if (sane_guest(opt) && guest_readable(opt + OPT_CTRL_TYPE, 4)) {
                    ctrl_type = G_LD8(opt + OPT_CTRL_TYPE);
                    rstick_act = G_LD8(opt + OPT_RSTICK_ACT);
                }
            }
#endif
            const char *synth_name = "pl_art_req";
            uint64_t synth_bits = 0ull;
            int clean_act = (!act_valid || is_clean_art_synth_act(act_st, act_no));
            if (!reload_wheel_art_hook_active() && clean_act) {
                if (ctrl_type == 2u) {
                    static const char *const k_zl_names[3] = {"zl+x", "zl+a", "zl+b"};
                    static const int k_zl_acts[3] = {ACTHOOK_ATTACK_X, ACTHOOK_ATTACK_A, ACTHOOK_DODGE};
                    synth_name = k_zl_names[k];
                    synth_bits = ACT_BIT(ACTHOOK_FIELD_ZL) | ACT_BIT(k_zl_acts[k]);
                } else if (ctrl_type == 0u && rstick_act == 0u) {
                    static const char *const k_dp_names[3] = {"dpad_right", "dpad_down", "dpad_left"};
                    static const int k_dp_acts[3] = {ACTHOOK_CROSS_RIGHT, ACTHOOK_CROSS_DOWN, ACTHOOK_CROSS_LEFT};
                    synth_name = k_dp_names[k];
                    synth_bits = ACT_BIT(k_dp_acts[k]);
                }
            }

            g_art_synth_slot = k;
            g_art_synth_until = frame + 2ull;
            g_art_synth_bits = synth_bits;
            reload_wheel_pad_trigger_art(k);
            riseaim_log("[riseaim/art] synth native art%d %s frames=2 ctrl_type=%u act=%x:%02x gauge=%d/%d frame=%llu\n",
                        k + 1, synth_name, (unsigned)(ctrl_type + 1u),
                        (unsigned)act_st, (unsigned)act_no,
                        (int)art_cur[k], (int)art_max[k], (unsigned long long)frame);
        }
    }
    if (g_art_synth_until) {
        int art_started = (act_valid && act_st >= 0x4000u) ||
                          (arts_valid && g_art_synth_slot >= 0 && g_art_synth_slot < 3 &&
                           art_cur[g_art_synth_slot] < art_max[g_art_synth_slot]);
        if (frame >= g_art_synth_until || art_started) {
            g_art_synth_until = 0;
            g_art_synth_bits = 0ull;
            g_art_synth_slot = -1;
        } else {
            /* Ensure held RB (Dash) never interferes with native Hunter Art synthesis frames */
            added &= ~ACT_BIT(ACTHOOK_DASH);
            added |= g_art_synth_bits;
        }
    }

    /* 11b. Optional Chat binding (default None -> native ZR preserved outside FIELD+HBG / KBM) */
    if ((act_mask >> PAD_ACT_CHAT) & 1u) {
        added |= ACT_BIT(ACTHOOK_FIELD_ZR);
        if ((act_rising >> PAD_ACT_CHAT) & 1u) {
            char bstr[32];
            format_pad_btn_pair(act_btn[PAD_ACT_CHAT], act_mod[PAD_ACT_CHAT], bstr, sizeof bstr);
            riseaim_log("[riseaim/pad] action=chat btn=%s frame=%llu\n",
                        bstr, (unsigned long long)frame);
        }
    }

    /* 12. Shoot (sheathed draw + empty-clip auto-reload + drawn fire) */
    if ((act_mask >> PAD_ACT_SHOOT) & 1u) {
        char btn_name[32];
        format_pad_btn_pair(act_btn[PAD_ACT_SHOOT], act_mod[PAD_ACT_SHOOT], btn_name, sizeof btn_name);
        int shoot_rising = (act_rising >> PAD_ACT_SHOOT) & 1u;

        AcquireSRWLockExclusive(&g_draw_lock);
        int from_fallback = 0;
        int drawn = leftdraw_fast_resolve_drawn(
            live_valid, live_drawn, &g_fallback_drawn, in_field_hbg,
            0, 0, &from_fallback);

        if (!drawn) {
            uint64_t mod_mask = ACT_BIT(ACTHOOK_FIELD_L) | ACT_BIT(ACTHOOK_ATTACK_X) | ACT_BIT(ACTHOOK_CHORD_XA);
            int modifier_blocked = ((hold[ACTHOOK_HBG_VAR] | added) & mod_mask) != 0ull;
            if (shoot_rising && !modifier_blocked && p_act_inject &&
                (!g_last_inject || tick - g_last_inject >= 120ull)) {
                g_last_inject = tick;
                g_retry_strip_mask = ACTHOOK_STRIP_PAD_DRAW;
                g_retry_from_sdl = 1;
                if (from_fallback) {
                    g_fallback_drawn = 1;
                    g_retry_until = 0;
                } else {
                    g_retry_until = tick + 400ull;
                    g_retry_at_frame = leftdraw_fast_retry_frame(frame);
                    g_retries = 0;
                }
                inject_x_mask(frame, ACTHOOK_STRIP_PAD_DRAW);
                g_pad_draw_pending = 1;
                g_pad_draw_deadline = tick + 1000ull;
                snprintf(g_pad_draw_btn, sizeof g_pad_draw_btn, "%s", btn_name);
                sync_fast_work_locked();
                ReleaseSRWLockExclusive(&g_draw_lock);

                stamp_frame0_attack_x(hold, pulse, nvars);
                riseaim_log("[leftdraw-fast] pad_draw trigger btn=%s frame=%llu drawn_before=0\n",
                            btn_name, (unsigned long long)frame);
                goto finish_pad_bits;
            }
            ReleaseSRWLockExclusive(&g_draw_lock);
        } else {
            int in_draw_win = (g_win_until && frame < g_win_until);
            ReleaseSRWLockExclusive(&g_draw_lock);
            if (!in_draw_win) {
                if (shoot_rising && !((act_mask >> PAD_ACT_RELOAD) & 1u) && !in_crouch &&
                    reload_wheel_try_pad_reload(btn_name, frame)) {
                    stamp_frame0_attack_x(hold, pulse, nvars);
                    goto finish_pad_bits;
                }
                added |= ACT_BIT(ACTHOOK_ATTACK_A);
                if (shoot_rising && (!g_pad_last_shoot_log_ms || tick - g_pad_last_shoot_log_ms >= 120ull)) {
                    g_pad_last_shoot_log_ms = tick;
                    riseaim_log("[riseaim/pad] action=shoot btn=%s drawn=1 frame=%llu\n",
                                btn_name, (unsigned long long)frame);
                }
            }
        }
    }

finish_pad_bits:;
    uint64_t new_pulse = added & ~g_prev_pad_hold_added;
    g_prev_pad_hold_added = added;
    hold[ACTHOOK_HBG_VAR] |= added;
    pulse[ACTHOOK_HBG_VAR] |= new_pulse;
    hold[0] |= added;
    pulse[0] |= new_pulse;
}

static void handle_attack_a_edge(int rising, int falling, int from_sdl) {
    if (sym_guest_state() != 1) return;
    if (!InterlockedCompareExchange(&g_fast_enabled, 0, 0)) return;
    if (!rising && !falling) return;

    uint64_t tick = GetTickCount64();
    const char *context = p_input_view_context ? p_input_view_context() : NULL;
    int weapon = p_input_view_weapon ? p_input_view_weapon() : -99;
    int in_field_hbg = (context && strcmp(context, "FIELD") == 0 && weapon == 4);

    uint32_t pl = 0;
    int live_drawn = 0;
    int live_valid = in_field_hbg ? read_live_drawn(&pl, &live_drawn) : 0;

    AcquireSRWLockExclusive(&g_draw_lock);
    int from_fallback = 0;
    int drawn = leftdraw_fast_resolve_drawn(
        live_valid, live_drawn, &g_fallback_drawn, in_field_hbg,
        0, 0, &from_fallback);

    if (rising) {
        g_retry_until = 0;  // 新点击接管；按住 A 时绝不补 X
        sync_fast_work_locked();
    }

    if (falling) {
        if (!g_release_armed) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            return;
        }
        g_release_armed = 0;
        sync_fast_work_locked();
        if (drawn) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            riseaim_log("[leftdraw-fast] skip reason=release_already_drawn");
            return;
        }
        if (!leftdraw_fast_should_inject_on_edge(rising, falling, 1, drawn) ||
            !p_act_inject || !p_present_count) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            riseaim_log("[leftdraw-fast] skip reason=release_not_ready valid=%d drawn=%d",
                        live_valid, drawn);
            return;
        }
        if (!from_sdl && !foreground_is_this_process()) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            riseaim_log("[leftdraw-fast] skip reason=release_not_foreground");
            return;
        }
        if (!in_field_hbg) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            riseaim_log("[leftdraw-fast] skip reason=release_live_ctx_weapon ctx=%s weapon=%d",
                        context ? context : "?", weapon);
            return;
        }
        if (ui_blocks_hunt_input()) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            riseaim_log("[leftdraw-fast] skip reason=release_ui_open");
            return;
        }
        uint64_t f2 = *p_present_count;
        g_retry_strip_mask = ACTHOOK_STRIP_ATTACK_A;
        inject_x(f2);
        g_last_inject = tick;
        if (from_fallback) {
            g_fallback_drawn = 1;
            g_retry_until = 0;
        } else {
            g_retry_until = tick + 400;
            g_retry_at_frame = leftdraw_fast_retry_frame(f2);
            g_retries = 0;
            g_retry_from_sdl = from_sdl;
        }
        sync_fast_work_locked();
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] inject-on-release frame=%llu source=%s",
                    (unsigned long long)f2, from_sdl ? "sdl" : "poll");
        return;
    }

    if (p_present_count && (!g_last_click_log || tick - g_last_click_log >= 1000)) {
        g_last_click_log = tick;
        riseaim_log("[leftdraw-fast] click frame=%llu ctx=%s weapon=%d drawn=%d source=%s pl=%08x",
                    (unsigned long long)*p_present_count,
                    context ? context : "?",
                    weapon,
                    drawn,
                    from_fallback ? "fallback" : "guest_mem",
                    pl);
    }
    if (g_last_inject && tick - g_last_inject < 120) {
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] skip reason=debounce");
        return;
    }
    if (!from_sdl && !foreground_is_this_process()) {
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] skip reason=not_foreground");
        return;
    }
    if (!p_act_inject || !p_input_view_context || !p_input_view_weapon || !p_present_count) {
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] skip reason=missing_symbol");
        return;
    }
    if (!in_field_hbg) {
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] skip reason=live_ctx_weapon ctx=%s weapon=%d",
                    context ? context : "?", weapon);
        return;
    }
    if (ui_blocks_hunt_input()) {
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] skip reason=ui_open");
        return;
    }
    if (from_fallback && (!g_last_fallback_note || tick - g_last_fallback_note >= 2000)) {
        g_last_fallback_note = tick;
        riseaim_log("[leftdraw-fast] note: live PL_DRAWN unavailable, fallback drawn=%d", drawn);
    }
    if (drawn) {
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] skip reason=already_drawn ctx=%s weapon=%d",
                    context, weapon);
        return;
    }
    if (g_hook_ok) {
        uint64_t fp = *p_present_count;
        g_retry_strip_mask = ACTHOOK_STRIP_ATTACK_A;
        inject_x(fp);
        g_last_inject = tick;
        if (from_fallback) {
            g_fallback_drawn = 1;
            g_retry_until = 0;
        } else {
            g_retry_until = tick + 400;
            g_retry_at_frame = leftdraw_fast_retry_frame(fp);
            g_retries = 0;
            g_retry_from_sdl = from_sdl;
        }
        sync_fast_work_locked();
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] press-inject frame=%llu source=%s",
                    (unsigned long long)fp, from_sdl ? "sdl" : "poll");
        return;
    }
    g_release_armed = 1;
    sync_fast_work_locked();
    ReleaseSRWLockExclusive(&g_draw_lock);
    riseaim_log("[leftdraw-fast] armed-release ctx=%s weapon=%d drawn=%d key=%s(vk=0x%X)\n",
                context, weapon, drawn,
                keymap_label(KM_ATTACK_A), keymap_vk(KM_ATTACK_A));
}

void leftdraw_fast_on_sdl_attack_a(int is_down) {
    if (!InterlockedCompareExchange(&g_fast_enabled, 0, 0)) return;
    handle_attack_a_edge(is_down ? 1 : 0, is_down ? 0 : 1, 1);
}

static DWORD WINAPI fast_watcher(LPVOID unused) {
    (void)unused;
    int last_atk_a_vk = keymap_vk(KM_ATTACK_A);
    int previous_left = keymap_is_down(KM_ATTACK_A);
    int prev_atk_x = 0, prev_weap_r = 0, prev_dash = 0, prev_item = 0;
    int fallback_edges_inited = 0;
    int prev_live_drawn = -1;
    uint64_t last_opt_poll_ms = 0;
    uint64_t last_pad_poll_ms = 0;

    while (!g_fast_stop) {
        if (sym_guest_state() != 1) {
            Sleep(20);
            continue;
        }
        LONG work = InterlockedCompareExchange(&g_fast_work_active, 0, 0);
        Sleep(work ? 4 : 16);
        uint64_t tick = GetTickCount64();

        if (!last_opt_poll_ms || tick - last_opt_poll_ms >= 200ull) {
            last_opt_poll_ms = tick;
            pad_config_poll_reload();
            pad_gameopts_poll(NULL);
        }
        if (!last_pad_poll_ms || tick - last_pad_poll_ms >= 500ull) {
            last_pad_poll_ms = tick;
            pad_layout_poll_sdl(0);
        }

        const char *context = p_input_view_context ? p_input_view_context() : NULL;
        int weapon = p_input_view_weapon ? p_input_view_weapon() : -99;
        int in_field_hbg = (context && strcmp(context, "FIELD") == 0 && weapon == 4);

        uint32_t pl = 0;
        int live_drawn = 0;
        int live_valid = in_field_hbg ? read_live_drawn(&pl, &live_drawn) : 0;

        int draw_edge = 0, sheathe_edge = 0;
        if (!live_valid) {
            int atk_x_down = keymap_is_down(KM_ATTACK_X);
            int weap_r_down = keymap_is_down(KM_WEAPON_R);
            int dash_down = keymap_is_down(KM_DASH);
            int item_down = keymap_is_down(KM_ITEM_USE);
            if (fallback_edges_inited) {
                draw_edge = (atk_x_down && !prev_atk_x) || (weap_r_down && !prev_weap_r);
                sheathe_edge = (dash_down && !prev_dash) || (item_down && !prev_item);
            }
            prev_atk_x = atk_x_down;
            prev_weap_r = weap_r_down;
            prev_dash = dash_down;
            prev_item = item_down;
            fallback_edges_inited = 1;
        } else {
            fallback_edges_inited = 0;
        }

        int cur_vk = keymap_vk(KM_ATTACK_A);
        int left_down = keymap_is_down(KM_ATTACK_A);
        if (cur_vk != last_atk_a_vk) {
            last_atk_a_vk = cur_vk;
            previous_left = left_down;
            AcquireSRWLockExclusive(&g_draw_lock);
            g_release_armed = 0;
            sync_fast_work_locked();
            ReleaseSRWLockExclusive(&g_draw_lock);
        }
        int rising = left_down && !previous_left;
        int falling = !left_down && previous_left;
        previous_left = left_down;

        char pad_done_btn[24] = "";
        uint64_t pad_done_frame = 0;

        int need_lock = (!live_valid && (draw_edge || sheathe_edge || !in_field_hbg)) ||
                        (live_valid && live_drawn != prev_live_drawn) ||
                        (InterlockedCompareExchange(&g_fast_work_active, 0, 0) != 0);
        if (live_valid) prev_live_drawn = live_drawn;
        else if (!in_field_hbg) prev_live_drawn = 0;

        if (need_lock) {
            AcquireSRWLockExclusive(&g_draw_lock);
            int from_fallback = 0;
            int drawn = leftdraw_fast_resolve_drawn(
                live_valid, live_drawn, &g_fallback_drawn, in_field_hbg,
                draw_edge, sheathe_edge, &from_fallback);

            if (g_pad_draw_pending) {
                if (live_valid && drawn) {
                    g_pad_draw_pending = 0;
                    snprintf(pad_done_btn, sizeof pad_done_btn, "%s", g_pad_draw_btn);
                    pad_done_frame = p_present_count ? *p_present_count : 0;
                } else if (tick > g_pad_draw_deadline) {
                    g_pad_draw_pending = 0;
                }
            }

            // Drawn already: stop suppressing at once, shots must reach the game.
            if (g_hook_ok && live_valid && drawn && g_win_until) {
                acthook_window(0, 0);
                g_win_until = 0;
            }
            if (g_win_until && p_present_count && *p_present_count >= g_win_until) {
                uint64_t n = acthook_suppressed_count();
                if (n != g_win_logged) {
                    riseaim_log("[leftdraw-fast] suppressed AttackA variants=%llu (window closed)",
                                (unsigned long long)(n - g_win_logged));
                    g_win_logged = n;
                }
                g_win_until = 0;
            }

            // 重试：前一段 X 完整释放一帧后，才允许制造新的上沿（仅在 live_valid 时确认未拔刀再重试）。
            if (g_retry_until && p_present_count && *p_present_count >= g_retry_at_frame) {
                if (!live_valid || drawn || !in_field_hbg || ui_blocks_hunt_input() ||
                    tick > g_retry_until || g_retries >= 4 ||
                    (!g_retry_from_sdl && !foreground_is_this_process())) {
                    g_retry_until = 0;
                } else if ((!left_down || g_hook_ok) && p_act_inject && g_retries < 4) {
                    g_retries++;
                    uint64_t fp = *p_present_count;
                    inject_x_mask(fp, g_retry_strip_mask);
                    g_retry_at_frame = leftdraw_fast_retry_frame(fp);
                    riseaim_log("[leftdraw-fast] retry %d frame=%llu", g_retries,
                                (unsigned long long)fp);
                }
            }
            sync_fast_work_locked();
            ReleaseSRWLockExclusive(&g_draw_lock);
        }

        if (pad_done_btn[0]) {
            riseaim_log("[leftdraw-fast] pad_draw done btn=%s frame=%llu drawn_before=0 drawn_after=1\n",
                        pad_done_btn, (unsigned long long)pad_done_frame);
        }

        if (rising || falling) {
            handle_attack_a_edge(rising, falling, 0);
        }
    }
    return 0;
}

void leftdraw_fast_start(int enabled) {
    if (!enabled) {
        InterlockedExchange(&g_fast_enabled, 0);
        riseaim_log("[leftdraw-fast] ProbeOnly=1, read-only (injection disabled)");
        return;
    }

    HMODULE executable = GetModuleHandleA(NULL);
    p_act_inject = (fn_act_inject)GetProcAddress(executable, "act_inject");
    p_input_view_context =
        (fn_input_view_context)GetProcAddress(executable, "input_view_context");
    p_input_view_weapon =
        (fn_input_view_weapon)GetProcAddress(executable, "input_view_weapon");
    p_hunt_menu_open = (fn_bool_void)GetProcAddress(executable, "input_view_hunt_menu_open");
    p_menuptr_open = (fn_bool_void)GetProcAddress(executable, "menuptr_open");
    p_chat_active = (fn_bool_void)GetProcAddress(executable, "chat_active");
    p_mouse_free = (fn_bool_void)GetProcAddress(executable, "host_input_mouse_free");
    p_textinput_active = (fn_bool_void)GetProcAddress(executable, "textinput_active");
    p_overlay_menu_open = (fn_bool_void)GetProcAddress(executable, "overlay_menu_open");
    p_act_art_keys = (fn_bool_void)GetProcAddress(executable, "act_art_keys");
    p_act_split = (fn_bool_void)GetProcAddress(executable, "act_split");
    p_act_injected = (fn_u64_u64)GetProcAddress(executable, "act_injected");
    p_input_get = (fn_input_get)GetProcAddress(executable, "input_get");
    p_present_count = (volatile uint64_t *)GetProcAddress(executable, "g_present_count");
    riseaim_log("[leftdraw-fast] symbols act_inject=%d input_view_context=%d "
                "input_view_weapon=%d g_present_count=%d overlay_menu_open=%d act_art_keys=%d\n",
                p_act_inject != NULL, p_input_view_context != NULL,
                p_input_view_weapon != NULL, p_present_count != NULL,
                p_overlay_menu_open != NULL, p_act_art_keys != NULL);

    {
        int port_art_keys = (p_act_art_keys && p_act_art_keys()) ? 1 : 0;
        memset(&g_art_status, 0, sizeof g_art_status);
        g_art_status.port_art_keys = port_art_keys;
        snprintf(g_art_status.delivery, sizeof g_art_status.delivery, "native");
        pad_diag_update_art(&g_art_status);
        memset(&g_gate_diag, 0, sizeof g_gate_diag);
        pad_diag_update_gate(&g_gate_diag);
        riseaim_log("[riseaim/art] startup_selfcheck port_art_keys=%d acthook_art_supported=%d -> art_delivery=native\n",
                    port_art_keys, port_art_keys);
    }

    {
        char nohook[8];
        DWORD nl = GetEnvironmentVariableA("MHGU_RISEAIM_NOHOOK", nohook, sizeof nohook);
        if (nl && nl < sizeof nohook && nohook[0] != '0') {
            riseaim_log("[leftdraw-fast] act_sample hook disabled by env; release-draw fallback");
        } else if (p_act_inject && p_present_count) {
            g_hook_ok = acthook_install(p_present_count);
        }
        riseaim_log("[leftdraw-fast] press-draw=%d", g_hook_ok);
    }

    AcquireSRWLockExclusive(&g_draw_lock);
    g_win_until = 0;
    g_win_logged = 0;
    g_last_inject = 0;
    g_last_click_log = 0;
    g_last_fallback_note = 0;
    g_retry_until = 0;
    g_retry_at_frame = 0;
    g_retry_strip_mask = ACTHOOK_STRIP_ATTACK_A;
    g_retries = 0;
    g_retry_from_sdl = 0;
    g_release_armed = 0;
    g_fallback_drawn = 0;
    g_prev_capture_mask = 0;
    g_prev_pad_act_mask = 0;
    g_prev_obs_act_mask = 0;
    g_chord_latched_btns = 0;
    g_prev_pad_hold_added = 0;
    g_gate_state = 0;
    g_gate_taken_last = -1;
    g_gate_sig_last = -1;
    g_prev_siege_sel_ui = -1;
    g_art_synth_slot = -1;
    g_art_synth_until = 0;
    g_art_synth_bits = 0ull;
    g_art_unequipped_logged = 0;
    memset(&g_func_tap_state, 0, sizeof g_func_tap_state);
    g_pad_last_shoot_log_ms = 0;
    g_pad_last_aim_log_ms = 0;
    g_pad_last_run_log_ms = 0;
    g_pad_last_nativer_log_ms = 0;
    g_crouch_pulse_mode = 0;
    g_crouch_pulse_until = 0;
    g_sneak_pulse_until = 0;
    g_sneak_engaged = 0;
    g_sneak_inited = 0;
    g_sneak_last_btn[0] = '\0';
    g_prev_lock_engaged = 0;
    g_lock_inited = 0;
    g_lock_last_btn[0] = '\0';
    g_pad_draw_pending = 0;
    g_pad_draw_deadline = 0;
    g_pad_draw_btn[0] = '\0';
    ReleaseSRWLockExclusive(&g_draw_lock);

    InterlockedExchange(&g_fast_enabled, 1);
    if (g_hook_ok) {
        acthook_set_sample_cb(on_act_sample_pad);
    }
    g_fast_stop = 0;
    g_fast_thread = CreateThread(NULL, 0, fast_watcher, NULL, 0, NULL);
    if (!g_fast_thread) {
        acthook_set_sample_cb(NULL);
        InterlockedExchange(&g_fast_enabled, 0);
        riseaim_log("[leftdraw-fast] skip reason=thread_create_failed err=%lu",
                    (unsigned long)GetLastError());
        return;
    }
    riseaim_log("[leftdraw-fast] enabled poll=2ms source=guest_mem(PL_DRAWN=0x114C) pad=act_sample key=%s(vk=0x%X)\n",
                keymap_label(KM_ATTACK_A), keymap_vk(KM_ATTACK_A));
}

void leftdraw_fast_stop(void) {
    InterlockedExchange(&g_fast_enabled, 0);
    acthook_set_sample_cb(NULL);
    g_fast_stop = 1;
    g_hook_ok = 0;
    if (g_fast_thread) {
        WaitForSingleObject(g_fast_thread, 1500);
        CloseHandle(g_fast_thread);
        g_fast_thread = NULL;
    }
    acthook_set_pad_walk(0, "", 0);
    input_set_hook_remove();
    acthook_remove();
}
