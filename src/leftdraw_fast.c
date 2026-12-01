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

/* ---- Guest address space & 0.20.3 verified offsets ---- */
#define GUEST_BASE_U64 0x10000000000ull
#define G2H_PTR(a)     ((const void *)(uintptr_t)(GUEST_BASE_U64 + (uint64_t)(uint32_t)(a)))
#define G_LD8(a)       (*(const volatile uint8_t *)G2H_PTR(a))
#define G_LD32(a)      (*(const volatile uint32_t *)G2H_PTR(a))

#define G_SPLAYER_PTR  0x01A85B58u
#define G_CONFIG_PTR   0x01A8CA48u
#define PL_DRAWN       0x114Cu
#define PL_LOCAL_FLAG  0x13CCu
#define PL_TARGET      0x32B4u

typedef void (*fn_act_inject)(int id, unsigned frames, uint64_t now);
typedef const char *(*fn_input_view_context)(void);
typedef int (*fn_input_view_weapon)(void);
typedef bool (*fn_bool_void)(void);
typedef int (*fn_int_void)(void);

extern void riseaim_log(const char *fmt, ...);
#ifndef LEFTDRAW_TEST
extern int reload_wheel_try_pad_reload(const char *btn_label, uint64_t frame);
#else
static int reload_wheel_try_pad_reload(const char *btn_label, uint64_t frame) {
    (void)btn_label;
    (void)frame;
    return 0;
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
static fn_int_void p_last_device;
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
static int g_prev_pad_a_down;
static int g_pad_draw_pending;
static uint64_t g_pad_draw_deadline;
static char g_pad_draw_btn[24];

// Inject a clean X: while the 8 frames run, strip_mask is stripped from the
// snapshot (act_hook.c), so a still-held fire button cannot make X+A.
static void inject_x_mask(uint64_t frame, uint64_t strip_mask) {
    if (g_hook_ok) {
        acthook_window_ex(frame, frame + 8, strip_mask);
        g_win_until = frame + 8;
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

static int ui_blocks_hunt_input(void) {
    if (p_hunt_menu_open && p_hunt_menu_open()) return 1;
    if (p_menuptr_open && p_menuptr_open()) return 1;
    if (p_chat_active && p_chat_active()) return 1;
    if (p_mouse_free && p_mouse_free()) return 1;
    if (p_textinput_active && p_textinput_active()) return 1;
    return 0;
}

static int guest_readable(uint32_t addr, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t p = (uintptr_t)(GUEST_BASE_U64 + (uint64_t)addr);
    if (!VirtualQuery((const void *)p, &mbi, sizeof mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
    return p + n <= (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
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

static uint32_t read_live_target(uint32_t pl) {
#ifdef LEFTDRAW_TEST
    (void)pl;
    return 0;
#else
    if (!sane_guest(pl) || !guest_readable(pl + PL_TARGET, 4)) return 0;
    return G_LD32(pl + PL_TARGET);
#endif
}

static const char *pad_code_name(int code) {
    if (code == ACTHOOK_PAD_LT) return "pad:lt";
    if (code == ACTHOOK_PAD_RT) return "pad:rt";
    switch (code - ACTHOOK_PAD_BASE) {
    case 0: return "pad:south";
    case 1: return "pad:east";
    case 2: return "pad:west";
    case 3: return "pad:north";
    case 9: return "pad:lb";
    case 10: return "pad:rb";
    default: return "pad:attack_a";
    }
}

int leftdraw_fast_should_inject_on_edge(int rising, int falling,
                                        int snapshot_valid, int drawn) {
    return !rising && falling && snapshot_valid && !drawn;
}

uint64_t leftdraw_fast_retry_frame(uint64_t injected_frame) {
    // act_inject(frame, 8) is active through frame + 7.  Leave frame + 8
    // released so a retry at frame + 9 is a new X press, not one long hold.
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

static void on_act_sample_pad(const ActHookHost *host, uint64_t *hold,
                              uint64_t *pulse, int nvars, uint64_t frame) {
    if (!InterlockedCompareExchange(&g_fast_enabled, 0, 0) || !host || !hold || !pulse) {
        return;
    }

    int pad_a_code = 0;
    int pad_a_down = 0;
    if (host->sw_sources && host->held) {
        int codes[16];
        int n = host->sw_sources(host->user, 0 /* BTN_A */, 0 /* dev 0 = pad */, codes, 16);
        for (int i = 0; i < n && i < 16; i++) {
            if (host->held(host->user, codes[i])) {
                pad_a_code = codes[i];
                pad_a_down = 1;
                break;
            }
        }
    }
    if (!pad_a_down && nvars > ACTHOOK_HBG_VAR &&
        ((hold[ACTHOOK_HBG_VAR] >> ACTHOOK_ATTACK_A) & 1ull) &&
        p_last_device && p_last_device() == 0 &&
        !keymap_is_down(KM_ATTACK_A) && !(host->sw_script & 1ull)) {
        pad_a_down = 1;
    }

    int pad_a_rising = pad_a_down && !g_prev_pad_a_down;
    g_prev_pad_a_down = pad_a_down;
    if (!pad_a_rising) return;

    const char *context = p_input_view_context ? p_input_view_context() : NULL;
    int weapon = p_input_view_weapon ? p_input_view_weapon() : -99;
    int in_field_hbg = (context && strcmp(context, "FIELD") == 0 && weapon == 4);
    int ui_blocked = ui_blocks_hunt_input();
    int modifier_blocked = 0;
    if (nvars > ACTHOOK_HBG_VAR) {
        uint64_t mod_mask = (1ull << ACTHOOK_FIELD_L) |
                            (1ull << ACTHOOK_ATTACK_X) |
                            (1ull << ACTHOOK_CHORD_XA);
        modifier_blocked = (hold[ACTHOOK_HBG_VAR] & mod_mask) != 0ull;
    }
    if (host->suppress || !in_field_hbg || ui_blocked || modifier_blocked) return;

    uint32_t pl = 0;
    int live_drawn = 0;
    int live_valid = read_live_drawn(&pl, &live_drawn);
    uint32_t target = live_valid ? read_live_target(pl) : 0u;
    const char *btn_name = pad_a_code ? pad_code_name(pad_a_code) : "pad:attack_a";
    uint64_t tick = GetTickCount64();

    AcquireSRWLockExclusive(&g_draw_lock);
    int from_fallback = 0;
    int drawn = leftdraw_fast_resolve_drawn(
        live_valid, live_drawn, &g_fallback_drawn, in_field_hbg,
        0, 0, &from_fallback);

    if (!drawn) {
        if (leftdraw_fast_pad_action(1, 0, 1, 0, 0, 0, target, 0, 0, 0, 0) != LEFTDRAW_PAD_DRAW) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            return;
        }
        if (g_last_inject && tick - g_last_inject < 120) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            return;
        }
        if (!p_act_inject) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            return;
        }
        g_last_inject = tick;
        g_retry_strip_mask = ACTHOOK_STRIP_PAD_DRAW;
        g_retry_from_sdl = 1;
        if (from_fallback) {
            g_fallback_drawn = 1;
            g_retry_until = 0;
        } else {
            g_retry_until = tick + 400;
            g_retry_at_frame = leftdraw_fast_retry_frame(frame);
            g_retries = 0;
        }
        inject_x_mask(frame, ACTHOOK_STRIP_PAD_DRAW);
        g_pad_draw_pending = 1;
        g_pad_draw_deadline = tick + 1000;
        snprintf(g_pad_draw_btn, sizeof g_pad_draw_btn, "%s", btn_name);
        ReleaseSRWLockExclusive(&g_draw_lock);

        stamp_frame0_attack_x(hold, pulse, nvars);
        riseaim_log("[leftdraw-fast] pad_draw trigger btn=%s frame=%llu drawn_before=0\n",
                    btn_name, (unsigned long long)frame);
        return;
    }

    ReleaseSRWLockExclusive(&g_draw_lock);
    if (reload_wheel_try_pad_reload(btn_name, frame)) {
        stamp_frame0_attack_x(hold, pulse, nvars);
    }
}

static void handle_attack_a_edge(int rising, int falling, int from_sdl) {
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

    if (rising) g_retry_until = 0;  // 新点击接管；按住 A 时绝不补 X

    if (falling) {
        if (!g_release_armed) {
            ReleaseSRWLockExclusive(&g_draw_lock);
            return;
        }
        g_release_armed = 0;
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
        ReleaseSRWLockExclusive(&g_draw_lock);
        riseaim_log("[leftdraw-fast] press-inject frame=%llu source=%s",
                    (unsigned long long)fp, from_sdl ? "sdl" : "poll");
        return;
    }
    g_release_armed = 1;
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
    int prev_atk_x = keymap_is_down(KM_ATTACK_X);
    int prev_weap_r = keymap_is_down(KM_WEAPON_R);
    int prev_dash = keymap_is_down(KM_DASH);
    int prev_item = keymap_is_down(KM_ITEM_USE);

    while (!g_fast_stop) {
        Sleep(2);
        uint64_t tick = GetTickCount64();

        const char *context = p_input_view_context ? p_input_view_context() : NULL;
        int weapon = p_input_view_weapon ? p_input_view_weapon() : -99;
        int in_field_hbg = (context && strcmp(context, "FIELD") == 0 && weapon == 4);

        int atk_x_down = keymap_is_down(KM_ATTACK_X);
        int weap_r_down = keymap_is_down(KM_WEAPON_R);
        int dash_down = keymap_is_down(KM_DASH);
        int item_down = keymap_is_down(KM_ITEM_USE);
        int draw_edge = (atk_x_down && !prev_atk_x) || (weap_r_down && !prev_weap_r);
        int sheathe_edge = (dash_down && !prev_dash) || (item_down && !prev_item);
        prev_atk_x = atk_x_down;
        prev_weap_r = weap_r_down;
        prev_dash = dash_down;
        prev_item = item_down;

        uint32_t pl = 0;
        int live_drawn = 0;
        int live_valid = in_field_hbg ? read_live_drawn(&pl, &live_drawn) : 0;

        int cur_vk = keymap_vk(KM_ATTACK_A);
        int left_down = keymap_is_down(KM_ATTACK_A);
        if (cur_vk != last_atk_a_vk) {
            last_atk_a_vk = cur_vk;
            previous_left = left_down;
            AcquireSRWLockExclusive(&g_draw_lock);
            g_release_armed = 0;
            ReleaseSRWLockExclusive(&g_draw_lock);
        }
        int rising = left_down && !previous_left;
        int falling = !left_down && previous_left;
        previous_left = left_down;

        char pad_done_btn[24] = "";
        uint64_t pad_done_frame = 0;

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
        ReleaseSRWLockExclusive(&g_draw_lock);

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
    p_last_device = (fn_int_void)GetProcAddress(executable, "host_input_last_device");
    p_present_count = (volatile uint64_t *)GetProcAddress(executable, "g_present_count");
    riseaim_log("[leftdraw-fast] symbols act_inject=%d input_view_context=%d "
                "input_view_weapon=%d g_present_count=%d",
                p_act_inject != NULL, p_input_view_context != NULL,
                p_input_view_weapon != NULL, p_present_count != NULL);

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
    g_prev_pad_a_down = 0;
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
    acthook_remove();
}
