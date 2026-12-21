#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "act_hook.h"
#include "keymap.h"
#include "leftdraw_fast.h"
#include "pad_config.h"
#include "sym_resolve.h"

extern void riseaim_log(const char *fmt, ...);

/* ---- Guest address space & runtime-resolved offsets ---- */
#define GUEST_BASE_U64 0x10000000000ull
#define G2H_PTR(a)     ((void *)(uintptr_t)(GUEST_BASE_U64 + (uint32_t)(a)))
#define G_LD8(a)       (*(const volatile uint8_t *)G2H_PTR(a))
#define G_LD16(a)      (*(const volatile uint16_t *)G2H_PTR(a))
#define G_LD32(a)      (*(const volatile uint32_t *)G2H_PTR(a))
#define G_ST8(a, v)    (*(volatile uint8_t *)G2H_PTR(a) = (uint8_t)(v))
#define G_ST32(a, v)   (*(volatile uint32_t *)G2H_PTR(a) = (uint32_t)(v))

#define G_SPLAYER_PTR    (g_riseaim_syms.players)
#define G_CONFIG_PTR     (g_riseaim_syms.game_ctx)
#define G_ITEM_TABLE_PTR 0x01A38D80u
#define G_QUEST_PTR      (g_riseaim_syms.quest)
#define PL_DRAWN         0x114Cu
#define PL_BG_PTR        0x13C4u
#define PL_INPUT_HELD    0x13F4u
#define PL_ART_REQ       0x143Cu
#define INPUT_WEAPON_R   0x8000u
#define PL_ACT_ST        0x2506u
#define PL_ACT_NO        0x250Au
#define PL_ITEM_FLAGS    0x253Cu
#define PL_AMMO_SLOT     0x2B80u
#define PL_AMMO_PREV     0x2B81u
#define PL_AMMO_CUR      0x2B82u
#define PL_AMMO_CUR2     0x2B83u
#define PL_AMMO_MAX      0x2B84u
#define PL_AMMO_MAX2     0x2B85u
#define PL_ITEM_SLOT     0x3298u
#define PL_BAR_MODE      0x329Au
#define PL_STATE_FLAGS   0x2770u
#define STATE_ITEM_BAR_OPEN     0x00000001u
#define STATE_SIEGE_AMMO_SELECT 0x00100000u
#define PREVIEW_HOLD_MS         550ull
#define PREVIEW_TEXT_BASE       0x00200000u
#define PREVIEW_TEXT_SIZE       0x013F1DECu

#define FN_BG_AMMO_CAP   0x002E1108u
#define FN_BG_AMMO_ENTRY 0x002E19B8u
#define FN_AMMO_IID_TO_AID 0x004793A4u
#define FN_PL_CAN_AMMO   0x0047C7ECu
#define FN_ART_HOOK      (g_riseaim_syms.fn_art_hook)
#define ART_HOOK_LR      0x004A7B88u
#define FN_ART_READY     (g_riseaim_syms.fn_art_ready)
#define FN_AMMO_GET_SLOT 0x00487FECu
#define FN_PLAYER_INIT   (g_riseaim_syms.fn_player_init)
#define FN_AMMO_ADD      (g_riseaim_syms.fn_ammo_add)
#define FN_AMMO_BAR      (g_riseaim_syms.fn_ammo_bar)
#define FN_AMMO_NEXT     0x004FE6FCu
#define FN_AMMO_SYNC     (g_riseaim_syms.fn_ammo_sync)
#define FN_AMMO_POUCH_CNT 0x004FFBA0u
#define FN_QUEST_STATE   0x005A5ED0u
#define VF_BAR_OPEN      0x25Cu
#define VF_AMMO_BUSY     0x5D0u

#define AMMO_POUCH_SLOTS_MAX 49u
#define AMMO_ENTRY_CAP       64u
#define AMMO_CLIP_HARD_CAP   13u

#define ACT_ST_WEAPON  0x10u
#define ACT_NO_RELOAD  0x01u

#define SDL_EVENT_WINDOW_FOCUS_LOST_ID 0x20Fu
#define SDL_EVENT_KEY_DOWN_ID          0x300u
#define SDL_EVENT_KEY_UP_ID            0x301u
#define SDL_EVENT_MOUSE_BUTTON_DOWN_ID 0x401u
#define SDL_EVENT_MOUSE_BUTTON_UP_ID   0x402u
#define SDL_EVENT_MOUSE_WHEEL_ID       0x403u
#define SDL_WHEEL_FLIPPED_VAL          1u

typedef struct CpuPrefix {
    uint32_t r[16];
} CpuPrefix;

typedef void (*fn_act_inject)(int id, unsigned frames, uint64_t now);
typedef const char *(*fn_input_view_context)(void);
typedef int (*fn_input_view_weapon)(void);
typedef bool (*fn_bool_void)(void);
typedef void (*fn_itembar_scroll)(int steps);
typedef void (*fn_host_input_event)(const void *ev);
typedef void *(*fn_dispatch_lookup)(uint32_t addr);
typedef uint32_t (*fn_hle_register)(const char *name, void (*fn)(CpuPrefix *));
typedef bool (*fn_fnhook_set_outer)(uint32_t addr, uint32_t detour);
typedef void (*fn_fnhook_call_next)(CpuPrefix *c, uint32_t addr);
typedef void (*fn_guest_call)(CpuPrefix *c, uint32_t addr);

static fn_act_inject p_act_inject;
static fn_input_view_context p_input_view_context;
static fn_input_view_weapon p_input_view_weapon;
static fn_bool_void p_hunt_menu_open;
static fn_bool_void p_menuptr_open;
static fn_bool_void p_chat_active;
static fn_bool_void p_mouse_free;
static fn_bool_void p_textinput_active;
static fn_itembar_scroll p_itembar_scroll;
static fn_dispatch_lookup p_dispatch_lookup;
static fn_hle_register p_hle_register;
static fn_fnhook_set_outer p_fnhook_set_outer;
static fn_fnhook_call_next p_fnhook_call_next;
static fn_guest_call p_guest_call;
static volatile uint64_t *p_present_count;

static volatile LONG g_enabled;
static volatile LONG g_siege_select_fix = 1;
static volatile LONG g_ammo_persist = 1;
static volatile LONG g_stop;
static HANDLE g_thread;
static volatile LONG g_ammo_steps;
static volatile LONG g_ammo_hook_installed;
static volatile LONG g_ammo_sync_hook_installed;
static volatile LONG g_ammo_add_hook_installed;
static volatile LONG g_pl_init_hook_installed;
static volatile LONG g_art_hook_installed;
static volatile LONG g_art_hook_mismatch_logged;
static volatile LONG g_preview_syms_state; /* 0=pending, 1=ok, -1=failed */
static uint32_t g_fn_item_bar;
static uint32_t g_fn_ui_se;
static uint32_t g_fn_hud_item_expand;
static uint32_t g_fn_hud_item_compact;
static uint32_t g_fn_hud_ammo_expand;
static uint32_t g_fn_hud_ammo_compact;
static volatile LONG g_item_bar_hook_installed;
static volatile LONG g_hud_item_exp_installed;
static volatile LONG g_hud_item_cmp_installed;
static volatile LONG g_hud_ammo_exp_installed;
static volatile LONG g_hud_ammo_cmp_installed;
static volatile LONG64 g_ammo_preview_until_ms;
static volatile LONG64 g_item_preview_until_ms;
static volatile LONG g_ammo_se_pending;
static volatile LONG g_item_se_pending;
static volatile LONG g_pad_art_req;
static volatile LONG g_ammo_reset_req = 1;
static volatile LONG g_sdl_ctrl_key;
static volatile LONG g_sdl_mod_ctrl;

typedef struct AmmoClipEntry {
    uint16_t iid;
    uint8_t clip;
    uint8_t used;
} AmmoClipEntry;

typedef struct AmmoClipState {
    uint32_t quest_pl;
    uint8_t initialized;
    uint8_t in_preload;
    AmmoClipEntry entries[AMMO_ENTRY_CAP];
} AmmoClipState;

/* Owned exclusively by guest CPU thread after hook registration. */
static AmmoClipState g_ammo_state;

static SRWLOCK g_wheel_lock = SRWLOCK_INIT;
static uint64_t g_last_wheel_ms;

static SRWLOCK g_reload_lock = SRWLOCK_INIT;
static SRWLOCK g_diag_lock = SRWLOCK_INIT;
static uint64_t g_last_diag_ms;
static uint64_t g_last_reload_ms;
static volatile LONG g_est_fps = 150;
static uint64_t g_win_until;
static uint64_t g_retry_until;
static uint64_t g_retry_at_frame;
static int g_retries;
static int g_retry_from_sdl;
static volatile LONG g_reload_work_active;

/* host_input_event detour state */
static fn_host_input_event g_hie_trampoline;
static SymX64Detour g_hie_detour;
static volatile LONG g_hie_installed;

/* itembar_scroll detour state */
static fn_itembar_scroll g_ibs_trampoline;
static SymX64Detour g_ibs_detour;
static volatile LONG g_ibs_installed;

static int sane_guest(uint32_t a) {
    return a >= 0x08000000u && a < 0xF0000000u && (a & 3u) == 0;
}

static int sane_guest_data(uint32_t a, uint32_t align_mask) {
    return a >= 0x00100000u && a < 0xF0000000u && (a & align_mask) == 0u;
}

static int guest_readable_rw(uint32_t addr, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t p = (uintptr_t)G2H_PTR(addr);
    if (!VirtualQuery((const void *)p, &mbi, sizeof mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
    return p + n <= (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
}

static int foreground_is_this_process(void) {
    HWND w = GetForegroundWindow();
    DWORD pid = 0;
    if (!w) return 0;
    GetWindowThreadProcessId(w, &pid);
    return pid == GetCurrentProcessId();
}

static uint32_t read_local_player(void) {
    uint32_t sp = G_LD32(G_SPLAYER_PTR);
    uint32_t gc = G_LD32(G_CONFIG_PTR);
    if (!sane_guest(sp) || !sane_guest(gc)) return 0;
    uint32_t slot = G_LD32(gc + 0x30u);
    if (slot >= 4u) return 0;
    uint32_t pl = G_LD32(sp + 0x1Cu + 4u * slot);
    return sane_guest(pl) ? pl : 0;
}

static int hunt_hbg_pad_ready(void) {
    if (sym_guest_state() != 1) return 0;
    if (!InterlockedCompareExchange(&g_enabled, 0, 0)) return 0;
    if (!p_input_view_context || !p_input_view_weapon) return 0;
    const char *ctx = p_input_view_context();
    if (!ctx || strcmp(ctx, "FIELD") != 0) return 0;
    if (p_input_view_weapon() != 4) return 0;
    if (p_hunt_menu_open && p_hunt_menu_open()) return 0;
    if (p_menuptr_open && p_menuptr_open()) return 0;
    if (p_chat_active && p_chat_active()) return 0;
    if (p_textinput_active && p_textinput_active()) return 0;
    return 1;
}

static int hunt_hbg_ready(void) {
    if (!hunt_hbg_pad_ready()) return 0;
    if (p_mouse_free && p_mouse_free()) return 0;
    return 1;
}

static int is_siege_ammo_select(uint32_t pl, uint16_t act_st, uint16_t act_no);

/* Clamp clip count against both magazine capacity and remaining pouch ammo. */
static uint8_t ammo_clamp_clip(uint8_t desired, uint8_t cap, uint32_t pouch) {
    if (pouch == 0u || cap == 0u) return 0u;
    uint32_t c = desired;
    if (c > cap) c = cap;
    if (c > pouch) c = pouch;
    if (c > 255u) c = 255u;
    return (uint8_t)c;
}

static void ammo_table_reset(AmmoClipState *st) {
    if (!st) return;
    memset(st->entries, 0, sizeof st->entries);
    st->quest_pl = 0u;
    st->initialized = 0u;
    st->in_preload = 0u;
}

static void ammo_table_set(AmmoClipState *st, uint16_t iid, uint8_t clip) {
    if (!st || iid == 0u) return;
    int first_free = -1;
    for (unsigned i = 0; i < AMMO_ENTRY_CAP; i++) {
        if (st->entries[i].used && st->entries[i].iid == iid) {
            st->entries[i].clip = clip;
            return;
        }
        if (!st->entries[i].used && first_free < 0) {
            first_free = (int)i;
        }
    }
    if (first_free >= 0) {
        st->entries[first_free].iid = iid;
        st->entries[first_free].clip = clip;
        st->entries[first_free].used = 1u;
    }
}

static int ammo_table_get(const AmmoClipState *st, uint16_t iid, uint8_t *out_clip) {
    if (!st || iid == 0u || !out_clip) return 0;
    for (unsigned i = 0; i < AMMO_ENTRY_CAP; i++) {
        if (st->entries[i].used && st->entries[i].iid == iid) {
            *out_clip = st->entries[i].clip;
            return 1;
        }
    }
    *out_clip = 0u;
    return 0;
}

/* ---- Guest ammo_bar / ammo_sync / ammo_add / player_init hooks ---- */
static uint32_t call_guest4(CpuPrefix *c, uint32_t fn,
                            uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3) {
    uint32_t saved[16];
    memcpy(saved, c->r, sizeof saved);
    c->r[0] = r0;
    c->r[1] = r1;
    c->r[2] = r2;
    c->r[3] = r3;
    p_guest_call(c, fn);
    uint32_t ret = c->r[0];
    memcpy(c->r, saved, sizeof saved);
    return ret;
}

static int ammo_persist_active_for_pl(uint32_t pl) {
    if (!InterlockedCompareExchange(&g_enabled, 0, 0)) return 0;
    if (!InterlockedCompareExchange(&g_ammo_persist, 0, 0)) return 0;
    if (!p_input_view_context || !p_input_view_weapon) return 0;
    const char *ctx = p_input_view_context();
    if (!ctx || strcmp(ctx, "FIELD") != 0) return 0;
    if (p_input_view_weapon() != 4) return 0;
    return sane_guest(pl) && pl == read_local_player();
}

static int read_slot_iid_pouch(CpuPrefix *c, uint32_t pl, uint32_t slot,
                               uint16_t *out_iid, uint32_t *out_pouch) {
    if (slot >= AMMO_POUCH_SLOTS_MAX) return 0;
    uint32_t ptr = call_guest4(c, FN_AMMO_GET_SLOT, pl, slot, 0u, 0u);
    if (!sane_guest_data(ptr, 1u)) return 0;
    uint16_t iid = G_LD16(ptr);
    if (iid == 0u) return 0;
    uint32_t raw_pouch = call_guest4(c, FN_AMMO_POUCH_CNT, pl, slot, 0u, 0u);
    *out_iid = iid;
    *out_pouch = ((int32_t)raw_pouch > 0) ? raw_pouch : 0u;
    return 1;
}

static uint8_t query_normal_ammo_cap(CpuPrefix *c, uint32_t pl, uint16_t iid) {
    uint32_t bg = G_LD32(pl + PL_BG_PTR);
    if (!sane_guest_data(bg, 3u)) return 0u;
    uint32_t p1 = G_LD32(G_ITEM_TABLE_PTR);
    uint32_t ita = sane_guest_data(p1, 3u) ? G_LD32(p1) : 0u;
    if (!sane_guest_data(ita, 3u)) return 0u;
    uint32_t aid = call_guest4(c, FN_AMMO_IID_TO_AID, ita, (uint32_t)iid, 0u, 0u) & 0xFFFFu;
    if (aid == 0x4Au) return 0u;
    uint32_t entry = call_guest4(c, FN_BG_AMMO_ENTRY, bg + 4u, aid, 0u, 0u);
    if (!sane_guest_data(entry, 3u)) return 0u;
    if (!(G_LD8(entry + 4u) & 1u)) return 0u;
    uint32_t cap = call_guest4(c, FN_BG_AMMO_CAP, entry, 0u, 0u, 0u) & 0xFFu;
    if (cap > AMMO_CLIP_HARD_CAP) cap = AMMO_CLIP_HARD_CAP;
    return (uint8_t)cap;
}

static void write_cur_ammo_clip(uint32_t pl, uint8_t clip) {
    G_ST8(pl + PL_AMMO_CUR, clip);
    G_ST8(pl + PL_AMMO_CUR2, clip);
}

static void ammo_state_preload_all(CpuPrefix *c, uint32_t pl) {
    ammo_table_reset(&g_ammo_state);
    g_ammo_state.in_preload = 1u;

    unsigned found_count = 0u;
    unsigned loaded_count = 0u;
    for (uint32_t s = 0u; s < AMMO_POUCH_SLOTS_MAX; s++) {
        uint16_t iid = 0u;
        uint32_t pouch = 0u;
        if (!read_slot_iid_pouch(c, pl, s, &iid, &pouch)) continue;
        uint8_t cap = query_normal_ammo_cap(c, pl, iid);
        if (cap == 0u) continue;
        uint8_t init_clip = ammo_clamp_clip(cap, cap, pouch);
        ammo_table_set(&g_ammo_state, iid, init_clip);
        found_count++;
        if (init_clip > 0u) loaded_count++;
    }
    g_ammo_state.in_preload = 0u;

    if (found_count == 0u) return;

    g_ammo_state.quest_pl = pl;
    g_ammo_state.initialized = 1u;

    uint8_t cur_slot = G_LD8(pl + PL_AMMO_SLOT);
    uint16_t cur_iid = 0u;
    uint32_t cur_pouch = 0u;
    if (G_LD8(pl + PL_BAR_MODE) == 0u &&
        !is_siege_ammo_select(pl, G_LD16(pl + PL_ACT_ST), G_LD16(pl + PL_ACT_NO)) &&
        read_slot_iid_pouch(c, pl, (uint32_t)cur_slot, &cur_iid, &cur_pouch)) {
        uint8_t saved = 0u;
        if (ammo_table_get(&g_ammo_state, cur_iid, &saved)) {
            uint8_t cap = G_LD8(pl + PL_AMMO_MAX);
            uint8_t cur_clip = ammo_clamp_clip(saved, cap, cur_pouch);
            write_cur_ammo_clip(pl, cur_clip);
            ammo_table_set(&g_ammo_state, cur_iid, cur_clip);
        }
    }

    riseaim_log("[riseaim/ammo] preload pl=0x%08x fireable=%u loaded=%u slot=%u cur=%u max=%u\n",
                pl, found_count, loaded_count, (unsigned)cur_slot,
                (unsigned)G_LD8(pl + PL_AMMO_CUR), (unsigned)G_LD8(pl + PL_AMMO_MAX));
}

static int ammo_ensure_preloaded(CpuPrefix *c, uint32_t pl) {
    LONG reset = InterlockedExchange(&g_ammo_reset_req, 0);
    if (reset || !g_ammo_state.initialized || g_ammo_state.quest_pl != pl) {
        ammo_state_preload_all(c, pl);
        return 1;
    }
    return 0;
}

static void ammo_sync_hook(CpuPrefix *c) {
    uint32_t pl = c->r[0];
    p_fnhook_call_next(c, FN_AMMO_SYNC);

    if (!ammo_persist_active_for_pl(pl) || g_ammo_state.in_preload) return;
    if (ammo_ensure_preloaded(c, pl)) return;

    if (G_LD8(pl + PL_BAR_MODE) != 0u) return;
    if (is_siege_ammo_select(pl, G_LD16(pl + PL_ACT_ST), G_LD16(pl + PL_ACT_NO))) return;

    uint8_t slot = G_LD8(pl + PL_AMMO_SLOT);
    uint8_t cap = G_LD8(pl + PL_AMMO_MAX);
    uint16_t iid = 0u;
    uint32_t pouch = 0u;
    if (!read_slot_iid_pouch(c, pl, (uint32_t)slot, &iid, &pouch)) {
        write_cur_ammo_clip(pl, 0u);
        return;
    }

    uint8_t saved = 0u;
    ammo_table_get(&g_ammo_state, iid, &saved);
    uint8_t restored = ammo_clamp_clip(saved, cap, pouch);
    write_cur_ammo_clip(pl, restored);
    ammo_table_set(&g_ammo_state, iid, restored);
}

static void ammo_add_hook(CpuPrefix *c) {
    uint32_t pl = c->r[0];
    p_fnhook_call_next(c, FN_AMMO_ADD);

    if (!ammo_persist_active_for_pl(pl) || !g_ammo_state.initialized || g_ammo_state.quest_pl != pl) {
        return;
    }

    uint8_t slot = G_LD8(pl + PL_AMMO_SLOT);
    uint16_t iid = 0u;
    uint32_t pouch = 0u;
    if (!read_slot_iid_pouch(c, pl, (uint32_t)slot, &iid, &pouch)) return;

    uint8_t new_cur = G_LD8(pl + PL_AMMO_CUR);
    uint8_t cur_max = G_LD8(pl + PL_AMMO_MAX);
    uint8_t normal_cap = query_normal_ammo_cap(c, pl, iid);
    uint8_t cap_limit = normal_cap ? normal_cap : cur_max;
    uint8_t to_save = ammo_clamp_clip(new_cur, cap_limit, pouch);
    ammo_table_set(&g_ammo_state, iid, to_save);
}

static void player_init_hook(CpuPrefix *c) {
    uint32_t pl = c->r[0];
    if (pl != 0u && pl == g_ammo_state.quest_pl) {
        g_ammo_state.initialized = 0u;
    }
    p_fnhook_call_next(c, FN_PLAYER_INIT);
}

static void art_check_hook(CpuPrefix *c) {
    uint32_t pl = c->r[0];
    uint32_t lr = c->r[14];
    p_fnhook_call_next(c, FN_ART_HOOK);
    if (lr != ART_HOOK_LR) return;
    if (!InterlockedCompareExchange(&g_enabled, 0, 0)) return;
    if (!hunt_hbg_pad_ready()) return;
    if (!sane_guest(pl) || pl != read_local_player()) return;
    uint32_t req = (uint32_t)InterlockedExchange(&g_pad_art_req, 0) & 7u;
    if (!req) return;

    uint16_t act_st = G_LD16(pl + PL_ACT_ST);
    uint16_t act_no = G_LD16(pl + PL_ACT_NO);
    if (is_siege_ammo_select(pl, act_st, act_no)) {
        riseaim_log("[riseaim/art] skip req=0x%x reason=siege_select act=%x:%02x\n",
                    req, (unsigned)act_st, (unsigned)act_no);
        return;
    }
    uint32_t qptr = guest_readable_rw(G_QUEST_PTR, 4) ? G_LD32(G_QUEST_PTR) : 0u;
    uint32_t q = (sane_guest_data(qptr, 3u) && guest_readable_rw(qptr, 4)) ? G_LD32(qptr) : 0u;
    if (sane_guest(q) && call_guest4(c, FN_QUEST_STATE, q, 5u, 0u, 0u) == 1u) {
        riseaim_log("[riseaim/art] skip req=0x%x reason=quest_state5 act=%x:%02x\n",
                    req, (unsigned)act_st, (unsigned)act_no);
        return;
    }
    uint32_t flags4bc = guest_readable_rw(pl + 0x4BCu, 4) ? G_LD32(pl + 0x4BCu) : 0u;
    if ((flags4bc & 0x2020u) != 0u || act_st == 0u || act_st >= 0x100u) {
        riseaim_log("[riseaim/art] skip req=0x%x reason=state_busy_guest act=%x:%02x flags4bc=0x%x\n",
                    req, (unsigned)act_st, (unsigned)act_no, flags4bc);
        return;
    }

    uint32_t ok_mask = 0u;
    for (int k = 0; k < 3; k++) {
        if (!((req >> k) & 1u)) continue;
        if (FN_ART_READY && call_guest4(c, FN_ART_READY, pl, (uint32_t)k, 0u, 0u) == 0u) {
            riseaim_log("[riseaim/art] skip art%d reason=not_ready_guest act=%x:%02x\n",
                        k + 1, (unsigned)act_st, (unsigned)act_no);
            continue;
        }
        ok_mask |= (1u << (unsigned)k);
    }
    if (!ok_mask) return;

    uint32_t next_req = G_LD32(pl + PL_ART_REQ) | ok_mask;
    G_ST32(pl + PL_ART_REQ, next_req);
    for (int k = 0; k < 3; k++) {
        if ((ok_mask >> k) & 1u) {
            riseaim_log("[riseaim/art] delivered native art%d pl=0x%08x req=0x%x pl_art_req=0x%x act_before=%x:%02x\n",
                        k + 1, pl, ok_mask, next_req, (unsigned)act_st, (unsigned)act_no);
        }
    }
}

static void ammo_bar_hook(CpuPrefix *c) {
    uint32_t pl = c->r[0];
    p_fnhook_call_next(c, FN_AMMO_BAR);

    if (ammo_persist_active_for_pl(pl)) {
        ammo_ensure_preloaded(c, pl);
    }

    LONG pending = InterlockedCompareExchange(&g_ammo_steps, 0, 0);
    if (pending == 0) return;

    if (!sane_guest(pl)) return;
    if (call_guest4(c, FN_PL_CAN_AMMO, pl, 1u, 0u, 0u) != 1u) {
        InterlockedExchange(&g_ammo_steps, 0);
        return;
    }

    uint16_t act_st = G_LD16(pl + PL_ACT_ST);
    if (act_st == 0x100u || act_st == 0x200u) {
        InterlockedExchange(&g_ammo_steps, 0);
        return;
    }

    uint32_t vt = G_LD32(pl);
    uint32_t busy_fn = vt ? G_LD32(vt + VF_AMMO_BUSY) : 0;
    if (!busy_fn || call_guest4(c, busy_fn, pl, 0u, 0u, 0u) != 0u) {
        InterlockedExchange(&g_ammo_steps, 0);
        return;
    }

    int dir = (pending > 0) ? 1 : -1;
    InterlockedExchangeAdd(&g_ammo_steps, -dir);

    uint32_t bar_fn = G_LD32(vt + VF_BAR_OPEN);
    uint32_t r3 = bar_fn ? call_guest4(c, bar_fn, pl, 0x100000u, 0u, 0u) : 0u;
    uint8_t cur = G_LD8(pl + PL_AMMO_SLOT);
    uint32_t next_dir;
    if (dir > 0) {
        next_dir = (cur == 0xFFu) ? 3u : 1u;
    } else {
        next_dir = (cur == 0xFFu) ? 2u : 0u;
    }
    uint32_t arg1 = (cur == 0xFFu) ? 0u : (uint32_t)cur;
    uint32_t new_slot = call_guest4(c, FN_AMMO_NEXT, pl, arg1, next_dir, r3) & 0xFFu;

    G_ST8(pl + PL_AMMO_SLOT, (uint8_t)new_slot);
    if (G_LD8(pl + PL_BAR_MODE) == 0u) {
        G_ST8(pl + PL_AMMO_PREV, (uint8_t)new_slot);
        G_ST8(pl + PL_AMMO_MAX2, G_LD8(pl + PL_AMMO_MAX));
    }
    call_guest4(c, FN_AMMO_SYNC, pl, 0u, 0u, 0u);
    G_ST32(pl + PL_ITEM_FLAGS, G_LD32(pl + PL_ITEM_FLAGS) | (dir > 0 ? 0x10u : 0x08u));

    if ((uint8_t)new_slot != cur && hunt_hbg_pad_ready() &&
        (G_LD32(pl + PL_STATE_FLAGS) & STATE_SIEGE_AMMO_SELECT) == 0u) {
        InterlockedExchange64(&g_ammo_preview_until_ms, (LONG64)(GetTickCount64() + PREVIEW_HOLD_MS));
        InterlockedExchange(&g_ammo_se_pending, 1);
    }
}

/* ---- Ticket 92 Part B: Native Item/Ammo Switch Preview Bubble + Sound Effect ---- */
static void preview_clear_state(void) {
    InterlockedExchange64(&g_ammo_preview_until_ms, 0);
    InterlockedExchange64(&g_item_preview_until_ms, 0);
    InterlockedExchange(&g_ammo_se_pending, 0);
    InterlockedExchange(&g_item_se_pending, 0);
}

static int resolve_preview_syms_once(void) {
    LONG st = InterlockedCompareExchange(&g_preview_syms_state, 0, 0);
    if (st != 0) return (int)st;

    if (!guest_readable_rw(PREVIEW_TEXT_BASE, 64)) return 0;

    static const struct {
        const char *name;
        uint32_t fallback_va;
        uint32_t words[6];
        uint32_t *dst;
    } k_specs[6] = {
        { "FN_ITEM_BAR",         0x004F7F38u, { 0xe92d4830u, 0xe1a04000u, 0xebfe0f62u, 0xe3500001u, 0x1a000069u, 0xe1a00004u }, &g_fn_item_bar },
        { "FN_UI_SE",            0x0074F260u, { 0xe3500006u, 0x812fff1eu, 0xe1a00100u, 0xe28f2004u, 0xe7900002u, 0xe080f002u }, &g_fn_ui_se },
        { "FN_HUD_ITEM_EXPAND",  0x00762E2Cu, { 0xe92d4830u, 0xe1a04000u, 0xeb002da7u, 0xe3a00000u, 0xe3a05000u, 0xeb040d4eu }, &g_fn_hud_item_expand },
        { "FN_HUD_ITEM_COMPACT", 0x00850D20u, { 0xe92d4ff0u, 0xe24dd024u, 0xe1a04000u, 0xe59f043cu, 0xe79f0000u, 0xe5900000u }, &g_fn_hud_item_compact },
        { "FN_HUD_AMMO_EXPAND",  0x008281E4u, { 0xe92d4070u, 0xe1a04000u, 0xebfd18b9u, 0xe1a00004u, 0xeb00001du, 0xe1a00004u }, &g_fn_hud_ammo_expand },
        { "FN_HUD_AMMO_COMPACT", 0x00853DF0u, { 0xe92d48f0u, 0xe24dd008u, 0xe1a04000u, 0xe59f0214u, 0xe79f0000u, 0xe5900000u }, &g_fn_hud_ammo_compact },
    };

    const uint32_t *w = (const uint32_t *)G2H_PTR(PREVIEW_TEXT_BASE);
    const uint32_t nwords = PREVIEW_TEXT_SIZE / 4u;
    uint32_t cands[6] = {0, 0, 0, 0, 0, 0};
    uint32_t first_va[6] = {0, 0, 0, 0, 0, 0};

    for (uint32_t i = 0; i + 6u <= nwords; i++) {
        uint32_t cur = w[i];
        if (cur != 0xe92d4830u && cur != 0xe3500006u &&
            cur != 0xe92d4ff0u && cur != 0xe92d4070u &&
            cur != 0xe92d48f0u) {
            continue;
        }
        for (int s = 0; s < 6; s++) {
            if (cur != k_specs[s].words[0]) continue;
            int ok = 1;
            for (int k = 1; k < 6; k++) {
                if (w[i + (uint32_t)k] != k_specs[s].words[k]) {
                    ok = 0;
                    break;
                }
            }
            if (ok) {
                if (cands[s] == 0u) first_va[s] = PREVIEW_TEXT_BASE + i * 4u;
                cands[s]++;
            }
        }
    }

    unsigned sig_ok = 0u;
    unsigned all_ok = 0u;
    bool known = sym_port_is_known();
    for (int s = 0; s < 6; s++) {
        if (cands[s] == 1u) {
            *(k_specs[s].dst) = first_va[s];
            sig_ok++;
            all_ok++;
        } else if (known) {
            *(k_specs[s].dst) = k_specs[s].fallback_va;
            all_ok++;
        } else {
            *(k_specs[s].dst) = 0u;
            riseaim_log("[riseaim/preview] FAIL sym=%s candidates=%u\n",
                        k_specs[s].name, (unsigned)cands[s]);
        }
    }

    int ok = (all_ok == 6u) ? 1 : -1;
    InterlockedExchange(&g_preview_syms_state, ok);
    riseaim_log("[riseaim/preview] hud_syms ok=%d sig=%u/6 item_bar=0x%08x ui_se=0x%08x item_exp=0x%08x item_cmp=0x%08x ammo_exp=0x%08x ammo_cmp=0x%08x\n",
                ok > 0 ? 1 : 0, sig_ok,
                g_fn_item_bar, g_fn_ui_se,
                g_fn_hud_item_expand, g_fn_hud_item_compact,
                g_fn_hud_ammo_expand, g_fn_hud_ammo_compact);
    return ok;
}

static void item_bar_outer_hook(CpuPrefix *c) {
    uint32_t pl = c->r[0];
    int valid_pl = sane_guest(pl);
    uint32_t orig_st = valid_pl ? G_LD32(pl + PL_STATE_FLAGS) : 0u;
    uint32_t pre_iflags = valid_pl ? G_LD32(pl + PL_ITEM_FLAGS) : 0u;
    uint16_t pre_slot = valid_pl ? G_LD16(pl + PL_ITEM_SLOT) : 0u;

    p_fnhook_call_next(c, g_fn_item_bar);

    if (!valid_pl || pl != read_local_player()) return;
    if (!hunt_hbg_pad_ready()) return;
    if ((orig_st & (STATE_ITEM_BAR_OPEN | STATE_SIEGE_AMMO_SELECT)) != 0u) return;

    uint32_t post_iflags = G_LD32(pl + PL_ITEM_FLAGS);
    uint16_t post_slot = G_LD16(pl + PL_ITEM_SLOT);
    if ((((post_iflags & ~pre_iflags) & 0x06u) != 0u) || (post_slot != pre_slot)) {
        InterlockedExchange64(&g_item_preview_until_ms, (LONG64)(GetTickCount64() + PREVIEW_HOLD_MS));
        InterlockedExchange(&g_item_se_pending, 1);
    }
}

static uint32_t preview_begin_hud_scope(volatile LONG64 *until_ms_ptr, uint32_t *out_orig_st) {
    if (!hunt_hbg_pad_ready()) {
        preview_clear_state();
        return 0u;
    }
    uint64_t until_ms = (uint64_t)InterlockedCompareExchange64(until_ms_ptr, 0, 0);
    if (!until_ms) return 0u;
    uint64_t now_ms = GetTickCount64();
    if (now_ms >= until_ms) {
        InterlockedCompareExchange64(until_ms_ptr, 0, (LONG64)until_ms);
        return 0u;
    }
    uint32_t pl = read_local_player();
    if (!pl) return 0u;
    uint32_t orig_st = G_LD32(pl + PL_STATE_FLAGS);
    if ((orig_st & (STATE_ITEM_BAR_OPEN | STATE_SIEGE_AMMO_SELECT)) != 0u) {
        return 0u;
    }
    *out_orig_st = orig_st;
    G_ST32(pl + PL_STATE_FLAGS, orig_st | STATE_ITEM_BAR_OPEN);
    return pl;
}

static void preview_end_hud_scope(uint32_t pl, uint32_t orig_st) {
    uint32_t cur_st = G_LD32(pl + PL_STATE_FLAGS);
    G_ST32(pl + PL_STATE_FLAGS, (cur_st & ~STATE_ITEM_BAR_OPEN) | (orig_st & STATE_ITEM_BAR_OPEN));
}

static void hud_ammo_expand_hook(CpuPrefix *c) {
    uint32_t widget = c->r[0];
    uint32_t orig_st = 0u;
    uint32_t pl = preview_begin_hud_scope(&g_ammo_preview_until_ms, &orig_st);
    if (!pl) {
        InterlockedExchange(&g_ammo_se_pending, 0);
        p_fnhook_call_next(c, g_fn_hud_ammo_expand);
        return;
    }

    uint32_t state_before = sane_guest(widget) ? G_LD32(widget + 0x50u) : 0u;
    p_fnhook_call_next(c, g_fn_hud_ammo_expand);
    preview_end_hud_scope(pl, orig_st);
    uint32_t state_after = sane_guest(widget) ? G_LD32(widget + 0x50u) : 0u;

    if (InterlockedExchange(&g_ammo_se_pending, 0) != 0) {
        const char *se_src = "native_ui_se_7";
        if (state_before != 2u && g_fn_ui_se != 0u) {
            call_guest4(c, g_fn_ui_se, 0u, 7u, 0u, 0u);
            se_src = "mod_ui_se_7";
        }
        riseaim_log("[riseaim/preview] kind=ammo widget=0x%08x state=%u->%u se=0x07(%s) hold_ms=%llu\n",
                    widget, (unsigned)state_before, (unsigned)state_after,
                    se_src, (unsigned long long)PREVIEW_HOLD_MS);
    }
}

static void hud_ammo_compact_hook(CpuPrefix *c) {
    uint32_t orig_st = 0u;
    uint32_t pl = preview_begin_hud_scope(&g_ammo_preview_until_ms, &orig_st);
    p_fnhook_call_next(c, g_fn_hud_ammo_compact);
    if (pl) preview_end_hud_scope(pl, orig_st);
}

static void hud_item_expand_hook(CpuPrefix *c) {
    uint32_t widget = c->r[0];
    uint32_t orig_st = 0u;
    uint32_t pl = preview_begin_hud_scope(&g_item_preview_until_ms, &orig_st);
    if (!pl) {
        InterlockedExchange(&g_item_se_pending, 0);
        p_fnhook_call_next(c, g_fn_hud_item_expand);
        return;
    }

    uint32_t state_before = sane_guest(widget) ? G_LD32(widget + 0x4Cu) : 0u;
    p_fnhook_call_next(c, g_fn_hud_item_expand);
    preview_end_hud_scope(pl, orig_st);
    uint32_t state_after = sane_guest(widget) ? G_LD32(widget + 0x4Cu) : 0u;

    if (InterlockedExchange(&g_item_se_pending, 0) != 0) {
        const char *se_src = "native_ui_se_7";
        if (state_before != 2u && g_fn_ui_se != 0u) {
            call_guest4(c, g_fn_ui_se, 0u, 7u, 0u, 0u);
            se_src = "mod_ui_se_7";
        }
        riseaim_log("[riseaim/preview] kind=item widget=0x%08x state=%u->%u se=0x07(%s) hold_ms=%llu\n",
                    widget, (unsigned)state_before, (unsigned)state_after,
                    se_src, (unsigned long long)PREVIEW_HOLD_MS);
    }
}

static void hud_item_compact_hook(CpuPrefix *c) {
    uint32_t orig_st = 0u;
    uint32_t pl = preview_begin_hud_scope(&g_item_preview_until_ms, &orig_st);
    p_fnhook_call_next(c, g_fn_hud_item_compact);
    if (pl) preview_end_hud_scope(pl, orig_st);
}

/* ---- R11 wheel routing + 120ms debounce ---- */
static void enqueue_ammo_step(int step) {
    for (;;) {
        LONG cur = InterlockedCompareExchange(&g_ammo_steps, 0, 0);
        LONG next = cur + step;
        if (next > 4) next = 4;
        if (next < -4) next = -4;
        if (InterlockedCompareExchange(&g_ammo_steps, next, cur) == cur) break;
    }
}

static void handle_wheel_step(int step) {
    uint64_t now = GetTickCount64();
    AcquireSRWLockExclusive(&g_wheel_lock);
    if (g_last_wheel_ms && (now - g_last_wheel_ms) < 120ull) {
        ReleaseSRWLockExclusive(&g_wheel_lock);
        return;
    }
    g_last_wheel_ms = now;
    ReleaseSRWLockExclusive(&g_wheel_lock);

    int ctrl = keymap_is_ctrl_down() ||
               InterlockedCompareExchange(&g_sdl_ctrl_key, 0, 0) ||
               InterlockedCompareExchange(&g_sdl_mod_ctrl, 0, 0);
    if (ctrl) {
        if (g_ibs_trampoline) g_ibs_trampoline(step);
        else if (p_itembar_scroll) p_itembar_scroll(step);
        riseaim_log("[riseaim/wheel] item %s (ctrl)\n", step > 0 ? "next" : "prev");
    } else {
        enqueue_ammo_step(step);
        riseaim_log("[riseaim/wheel] ammo %s (delta=%+d)\n", step > 0 ? "next" : "prev", step);
    }
}

static void hooked_itembar_scroll(int steps) {
    if (!steps || !hunt_hbg_ready()) {
        if (g_ibs_trampoline) g_ibs_trampoline(steps);
        return;
    }
    handle_wheel_step(steps > 0 ? 1 : -1);
}

/* ---- R10 auto-reload trigger ---- */
static int vk_matches_sdl_mouse(int vk, uint8_t btn) {
    switch (btn) {
    case 1: return vk == VK_LBUTTON;
    case 2: return vk == VK_MBUTTON;
    case 3: return vk == VK_RBUTTON;
    case 4: return vk == VK_XBUTTON1;
    case 5: return vk == VK_XBUTTON2;
    default: return 0;
    }
}

static int vk_matches_sdl_scancode(int vk, uint32_t sc) {
    if (!vk || !sc) return 0;
    if (vk >= 0x41 && vk <= 0x5A) return sc == (uint32_t)(4 + (vk - 0x41));
    if (vk >= 0x31 && vk <= 0x39) return sc == (uint32_t)(30 + (vk - 0x31));
    if (vk == 0x30) return sc == 39u;
    if (vk >= VK_F1 && vk <= VK_F12) return sc == (uint32_t)(58 + (vk - VK_F1));
    switch (vk) {
    case VK_SPACE:    return sc == 44u;
    case VK_RETURN:   return sc == 40u || sc == 88u;
    case VK_TAB:      return sc == 43u;
    case VK_BACK:     return sc == 42u;
    case VK_ESCAPE:   return sc == 41u;
    case VK_LSHIFT:   return sc == 225u;
    case VK_RSHIFT:   return sc == 229u;
    case VK_SHIFT:    return sc == 225u || sc == 229u;
    case VK_LCONTROL: return sc == 224u;
    case VK_RCONTROL: return sc == 228u;
    case VK_CONTROL:  return sc == 224u || sc == 228u;
    case VK_LMENU:    return sc == 226u;
    case VK_RMENU:    return sc == 230u;
    case VK_MENU:     return sc == 226u || sc == 230u;
    case VK_UP:       return sc == 82u;
    case VK_DOWN:     return sc == 81u;
    case VK_LEFT:     return sc == 80u;
    case VK_RIGHT:    return sc == 79u;
    default:          return 0;
    }
}

static unsigned calc_reload_frames(void) {
    LONG fps = InterlockedCompareExchange(&g_est_fps, 0, 0);
    if (fps < 30) fps = 30;
    if (fps > 300) fps = 300;
    long frames = (fps * 200L + 999L) / 1000L;
    if (frames < 10L) frames = 10L;
    if (frames > 40L) frames = 40L;
    return (unsigned)frames;
}

static int is_aiming_state(uint32_t pl, uint16_t act_st, uint16_t act_no) {
    if (!pl) return 0;
    if (G_LD32(pl + PL_INPUT_HELD) & INPUT_WEAPON_R) return 1;
    if (act_st == 1u && (act_no == 0x2Du || act_no == 0x2Eu || act_no == 0x2Fu)) return 1;
    if (act_st == 2u && act_no == 0x10u) return 1;
    return 0;
}

static int is_siege_select_action(uint16_t act_st, uint16_t act_no) {
    if (act_st != ACT_ST_WEAPON) return 0;
    switch (act_no) {
    case 0x1Au:
    case 0x22u:
    case 0x25u: case 0x26u: case 0x27u: case 0x28u: case 0x29u:
    case 0x2Cu: case 0x34u: case 0x39u:
    case 0x59u: case 0x5Bu: case 0x5Du: case 0x5Eu:
        return 1;
    default:
        return 0;
    }
}

static int is_siege_ammo_select_values(int fix_enabled, uint32_t state_flags,
                                       uint16_t act_st, uint16_t act_no) {
    if (!fix_enabled) return 0;
    if (state_flags & STATE_SIEGE_AMMO_SELECT) return 1;
    return is_siege_select_action(act_st, act_no);
}

static int is_siege_ammo_select(uint32_t pl, uint16_t act_st, uint16_t act_no) {
    if (!pl) return 0;
    int fix = (int)InterlockedCompareExchange(&g_siege_select_fix, 0, 0);
    return is_siege_ammo_select_values(fix, G_LD32(pl + PL_STATE_FLAGS), act_st, act_no);
}

static void log_reload_diag(int empty, int atk_a_edge, int injected,
                            uint16_t act_st, uint16_t act_no, int aim,
                            uint8_t ammo_cur, uint8_t ammo_max,
                            uint8_t drawn, const char *note) {
    uint64_t now = GetTickCount64();
    AcquireSRWLockExclusive(&g_diag_lock);
    if (g_last_diag_ms && (now - g_last_diag_ms) < 1000ull) {
        ReleaseSRWLockExclusive(&g_diag_lock);
        return;
    }
    g_last_diag_ms = now;
    ReleaseSRWLockExclusive(&g_diag_lock);

    riseaim_log("[riseaim/reload] diag empty=%d atkA_edge=%d injected=%d act=%04x:%03x aim=%d cur=%u max=%u drawn=%u note=%s\n",
                empty, atk_a_edge, injected,
                (unsigned)act_st, (unsigned)act_no, aim,
                (unsigned)ammo_cur, (unsigned)ammo_max, (unsigned)drawn,
                note ? note : "");
}

static int try_auto_reload_impl(int from_sdl_event, const char *pad_btn_label,
                                uint64_t frame_override) {
    int is_pad = (pad_btn_label != NULL);
    if (!from_sdl_event && !foreground_is_this_process()) return 0;
    uint32_t pl = read_local_player();
    uint8_t drawn = pl ? G_LD8(pl + PL_DRAWN) : 0;
    uint8_t ammo_cur = pl ? G_LD8(pl + PL_AMMO_CUR) : 0;
    uint8_t ammo_max = pl ? G_LD8(pl + PL_AMMO_MAX) : 0;
    uint16_t act_st = pl ? G_LD16(pl + PL_ACT_ST) : 0;
    uint16_t act_no = pl ? G_LD16(pl + PL_ACT_NO) : 0;
    int aim = is_aiming_state(pl, act_st, act_no);
    int empty = (pl && ammo_max > 0 && ammo_cur == 0) ? 1 : 0;

    if (!(is_pad ? hunt_hbg_pad_ready() : hunt_hbg_ready())) {
        if (!is_pad && p_input_view_weapon && p_input_view_weapon() == 4) {
            log_reload_diag(empty, 1, 0, act_st, act_no, aim, ammo_cur, ammo_max, drawn, "not_ready");
        }
        return 0;
    }
    if (!pl || !drawn) {
        if (!is_pad) {
            log_reload_diag(empty, 1, 0, act_st, act_no, aim, ammo_cur, ammo_max, drawn, pl ? "not_drawn" : "no_player");
        }
        return 0;
    }
    if (is_siege_ammo_select(pl, act_st, act_no)) {
        if (!is_pad) {
            log_reload_diag(empty, 1, 0, act_st, act_no, aim, ammo_cur, ammo_max, drawn, "siege_select");
        }
        return 0;
    }
    if (ammo_max == 0 || ammo_cur > 0) {
        if (!is_pad) {
            log_reload_diag(empty, 1, 0, act_st, act_no, aim, ammo_cur, ammo_max, drawn, "not_empty");
        }
        return 0;
    }
    if (act_st == ACT_ST_WEAPON && act_no == ACT_NO_RELOAD) {
        if (!is_pad) {
            log_reload_diag(empty, 1, 0, act_st, act_no, aim, ammo_cur, ammo_max, drawn, "already_reloading");
        }
        return is_pad ? 0 : 1;
    }
    if (!p_act_inject || !p_present_count) {
        if (!is_pad) {
            log_reload_diag(empty, 1, 0, act_st, act_no, aim, ammo_cur, ammo_max, drawn, "no_syms");
        }
        return 0;
    }

    uint64_t tick = GetTickCount64();
    AcquireSRWLockExclusive(&g_reload_lock);
    if (g_last_reload_ms && (tick - g_last_reload_ms) < 200ull) {
        ReleaseSRWLockExclusive(&g_reload_lock);
        if (!is_pad) {
            log_reload_diag(empty, 1, 0, act_st, act_no, aim, ammo_cur, ammo_max, drawn, "cooldown");
        }
        return is_pad ? 0 : 1;
    }
    uint64_t fp = frame_override ? frame_override : *p_present_count;
    unsigned win = calc_reload_frames();
    if (acthook_installed()) {
        acthook_window(fp, fp + (uint64_t)win);
        g_win_until = fp + (uint64_t)win;
    }
    p_act_inject(ACTHOOK_ATTACK_X, win, fp);
    g_last_reload_ms = tick;
    g_retry_until = tick + 600ull;
    g_retry_at_frame = fp + (uint64_t)win + 1ull;
    g_retries = 0;
    g_retry_from_sdl = from_sdl_event;
    InterlockedExchange(&g_reload_work_active, (g_win_until || g_retry_until) ? 1L : 0L);
    ReleaseSRWLockExclusive(&g_reload_lock);

    log_reload_diag(empty, 1, 1, act_st, act_no, aim, ammo_cur, ammo_max, drawn,
                    is_pad ? "pad_inject" : (from_sdl_event ? "sdl_inject" : "poll_inject"));
    if (is_pad) {
        riseaim_log("[riseaim/reload] pad_reload trigger btn=%s frame=%llu cur=0 max=%u aim=%d\n",
                    pad_btn_label, (unsigned long long)fp, (unsigned)ammo_max, aim);
        riseaim_log("[riseaim/reload] empty -> reload (source=%s) frame=%llu\n",
                    aim ? "pad-aim-auto" : "pad-auto",
                    (unsigned long long)fp);
    } else {
        riseaim_log("[riseaim/reload] empty -> reload (source=%s) frame=%llu\n",
                    aim ? "aim-auto" : "auto",
                    (unsigned long long)fp);
    }
    return 1;
}

static int try_auto_reload(int from_sdl_event) {
    return try_auto_reload_impl(from_sdl_event, NULL, 0);
}

int reload_wheel_try_pad_reload(const char *btn_label, uint64_t frame) {
    return try_auto_reload_impl(1, btn_label ? btn_label : "pad:attack_a", frame);
}

void reload_wheel_pad_ammo_step(int delta) {
    if (!hunt_hbg_pad_ready() || !delta) return;
    enqueue_ammo_step(delta > 0 ? 1 : -1);
}

void reload_wheel_pad_item_step(int delta) {
    if (!hunt_hbg_pad_ready() || !delta) return;
    int step = delta > 0 ? 1 : -1;
    if (g_ibs_trampoline) g_ibs_trampoline(step);
    else if (p_itembar_scroll && !g_ibs_installed) p_itembar_scroll(step);
}

void reload_wheel_pad_trigger_art(int art_idx) {
    if (!hunt_hbg_pad_ready() || art_idx < 0 || art_idx > 2) return;
    InterlockedOr(&g_pad_art_req, (LONG)(1u << (unsigned)art_idx));
}

int reload_wheel_art_hook_active(void) {
    return InterlockedCompareExchange(&g_art_hook_installed, 0, 0) != 0;
}

/* ---- In-process host_input_event detour ---- */
static void hooked_host_input_event(const void *ev) {
    if (!ev) {
        g_hie_trampoline(ev);
        return;
    }

    uint32_t type = *(const uint32_t *)ev;
    const uint8_t *bytes = (const uint8_t *)ev;

    if (type == SDL_EVENT_KEY_DOWN_ID) {
        uint32_t sc = *(const uint32_t *)(bytes + 0x18);
        uint16_t mod = *(const uint16_t *)(bytes + 0x20);
        uint8_t rep = *(const uint8_t *)(bytes + 0x25);
        keymap_on_sdl_key(sc, 1);
        if (sc == 224u || sc == 228u) {
            InterlockedExchange(&g_sdl_ctrl_key, 1);
        } else if (mod & 0x00C0u) {
            InterlockedExchange(&g_sdl_mod_ctrl, 1);
        }
        if (!rep && vk_matches_sdl_scancode(keymap_vk(KM_ATTACK_A), sc)) {
            if (try_auto_reload(1)) return;
            leftdraw_fast_on_sdl_attack_a(1);
        }
    } else if (type == SDL_EVENT_KEY_UP_ID) {
        uint32_t sc = *(const uint32_t *)(bytes + 0x18);
        keymap_on_sdl_key(sc, 0);
        if (sc == 224u || sc == 228u) {
            InterlockedExchange(&g_sdl_ctrl_key, 0);
        } else {
            InterlockedExchange(&g_sdl_mod_ctrl, 0);
        }
        if (vk_matches_sdl_scancode(keymap_vk(KM_ATTACK_A), sc)) {
            leftdraw_fast_on_sdl_attack_a(0);
        }
    } else if (type == SDL_EVENT_MOUSE_BUTTON_DOWN_ID) {
        uint8_t btn = *(const uint8_t *)(bytes + 0x18);
        keymap_on_sdl_mouse(btn, 1);
        if (vk_matches_sdl_mouse(keymap_vk(KM_ATTACK_A), btn)) {
            if (try_auto_reload(1)) return;
            leftdraw_fast_on_sdl_attack_a(1);
        }
    } else if (type == SDL_EVENT_MOUSE_BUTTON_UP_ID) {
        uint8_t btn = *(const uint8_t *)(bytes + 0x18);
        keymap_on_sdl_mouse(btn, 0);
        if (vk_matches_sdl_mouse(keymap_vk(KM_ATTACK_A), btn)) {
            leftdraw_fast_on_sdl_attack_a(0);
        }
    } else if (type == SDL_EVENT_WINDOW_FOCUS_LOST_ID) {
        InterlockedExchange(&g_sdl_ctrl_key, 0);
        InterlockedExchange(&g_sdl_mod_ctrl, 0);
        keymap_on_sdl_focus_lost();
    } else if (type == SDL_EVENT_MOUSE_WHEEL_ID && hunt_hbg_ready()) {
        uint32_t dir_flag = *(const uint32_t *)(bytes + 0x20);
        int32_t iy = *(const int32_t *)(bytes + 0x30);
        int notches = (dir_flag == SDL_WHEEL_FLIPPED_VAL) ? -iy : iy;
        if (notches != 0) {
            int step = (notches > 0) ? -1 : 1;
            handle_wheel_step(step);
        }
        return;
    }

    g_hie_trampoline(ev);
}

#if defined(_WIN64)
static int install_hie_hook(void) {
    if (g_hie_installed) return 1;
    HMODULE exe = GetModuleHandleA(NULL);
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "host_input_event");
    if (!target) {
        riseaim_log("[riseaim/wheel] skip: host_input_event missing\n");
        return 0;
    }
    if (!sym_install_x64_detour("host_input_event", target, (const void *)hooked_host_input_event,
                                14, &g_hie_detour, riseaim_log)) {
        riseaim_log("[riseaim/wheel] skip: host_input_event detour failed\n");
        return 0;
    }
    g_hie_trampoline = (fn_host_input_event)g_hie_detour.trampoline;
    g_hie_installed = 1;
    keymap_set_sdl_tracking(1);
    riseaim_log("[riseaim/wheel] host_input_event hook installed=%p\n", (void *)target);
    return 1;
}

static void remove_hie_hook(void) {
    if (!g_hie_installed) return;
    keymap_set_sdl_tracking(0);
    sym_remove_x64_detour(&g_hie_detour, riseaim_log);
    g_hie_installed = 0;
}

static int install_ibs_hook(void) {
    if (g_ibs_installed) return 1;
    HMODULE exe = GetModuleHandleA(NULL);
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "itembar_scroll");
    if (!target) {
        riseaim_log("[riseaim/wheel] skip: itembar_scroll missing\n");
        return 0;
    }
    if (!sym_install_x64_detour("itembar_scroll", target, (const void *)hooked_itembar_scroll,
                                14, &g_ibs_detour, riseaim_log)) {
        riseaim_log("[riseaim/wheel] skip: itembar_scroll detour failed\n");
        return 0;
    }
    g_ibs_trampoline = (fn_itembar_scroll)g_ibs_detour.trampoline;
    g_ibs_installed = 1;
    riseaim_log("[riseaim/wheel] itembar_scroll hook installed=%p\n", (void *)target);
    return 1;
}

static void remove_ibs_hook(void) {
    if (!g_ibs_installed) return;
    sym_remove_x64_detour(&g_ibs_detour, riseaim_log);
    g_ibs_installed = 0;
}
#else
static int install_hie_hook(void) { return 0; }
static void remove_hie_hook(void) {}
static int install_ibs_hook(void) { return 0; }
static void remove_ibs_hook(void) {}
#endif

static int try_install_one_hle(uint32_t guest_fn, const char *name,
                               void (*hook_fn)(CpuPrefix *),
                               volatile LONG *flag) {
    if (InterlockedCompareExchange(flag, 0, 0)) return 1;
    if (!p_dispatch_lookup(guest_fn)) return 0;
    uint32_t hle_addr = p_hle_register(name, hook_fn);
    if (!hle_addr) return 0;
    if (!p_fnhook_set_outer(guest_fn, hle_addr)) {
        riseaim_log("[riseaim/wheel] hook failed name=%s fn=0x%08x\n", name, guest_fn);
        return 0;
    }
    InterlockedExchange(flag, 1);
    return 1;
}

static void try_install_ammo_hook(void) {
    if (!p_dispatch_lookup || !p_hle_register || !p_fnhook_set_outer ||
        !p_fnhook_call_next || !p_guest_call) {
        return;
    }
    if (sym_resolve_guest_once(riseaim_log) <= 0) {
        return;
    }
    if (!g_ammo_hook_installed &&
        try_install_one_hle(FN_AMMO_BAR, "riseaim:ammo_bar", ammo_bar_hook, &g_ammo_hook_installed)) {
        riseaim_log("[riseaim/wheel] ammo_bar hook installed=1\n");
    }
    if (!g_ammo_sync_hook_installed &&
        try_install_one_hle(FN_AMMO_SYNC, "riseaim:ammo_sync", ammo_sync_hook, &g_ammo_sync_hook_installed)) {
        riseaim_log("[riseaim/ammo] ammo_sync hook installed=1\n");
    }
    if (!g_ammo_add_hook_installed &&
        try_install_one_hle(FN_AMMO_ADD, "riseaim:ammo_add", ammo_add_hook, &g_ammo_add_hook_installed)) {
        riseaim_log("[riseaim/ammo] ammo_add hook installed=1\n");
    }
    if (!g_pl_init_hook_installed &&
        try_install_one_hle(FN_PLAYER_INIT, "riseaim:player_init", player_init_hook, &g_pl_init_hook_installed)) {
        riseaim_log("[riseaim/ammo] player_init hook installed=1\n");
    }
    if (!g_art_hook_installed && FN_ART_HOOK && guest_readable_rw(FN_ART_HOOK, 4)) {
        uint32_t w_art = G_LD32(FN_ART_HOOK);
        if (w_art == 0xE92D4070u) {
            if (try_install_one_hle(FN_ART_HOOK, "riseaim:art_check", art_check_hook, &g_art_hook_installed)) {
                riseaim_log("[riseaim/art] art_check hook installed=1 fn=0x%08x art_ready=0x%08x (collision-free)\n",
                            FN_ART_HOOK, FN_ART_READY);
            }
        } else if (w_art != 0u && !InterlockedExchange(&g_art_hook_mismatch_logged, 1)) {
            riseaim_log("[riseaim/art] ERROR art_check prologue mismatch: fn=0x%08x word=0x%08x\n",
                        FN_ART_HOOK, w_art);
        }
    }
    if (resolve_preview_syms_once() > 0) {
        if (!g_item_bar_hook_installed &&
            try_install_one_hle(g_fn_item_bar, "riseaim:item_bar", item_bar_outer_hook, &g_item_bar_hook_installed)) {
            riseaim_log("[riseaim/preview] item_bar hook installed=1 fn=0x%08x\n", g_fn_item_bar);
        }
        if (!g_hud_item_exp_installed &&
            try_install_one_hle(g_fn_hud_item_expand, "riseaim:hud_item_exp", hud_item_expand_hook, &g_hud_item_exp_installed)) {
            riseaim_log("[riseaim/preview] hud_item_exp hook installed=1 fn=0x%08x\n", g_fn_hud_item_expand);
        }
        if (!g_hud_item_cmp_installed &&
            try_install_one_hle(g_fn_hud_item_compact, "riseaim:hud_item_cmp", hud_item_compact_hook, &g_hud_item_cmp_installed)) {
            riseaim_log("[riseaim/preview] hud_item_cmp hook installed=1 fn=0x%08x\n", g_fn_hud_item_compact);
        }
        if (!g_hud_ammo_exp_installed &&
            try_install_one_hle(g_fn_hud_ammo_expand, "riseaim:hud_ammo_exp", hud_ammo_expand_hook, &g_hud_ammo_exp_installed)) {
            riseaim_log("[riseaim/preview] hud_ammo_exp hook installed=1 fn=0x%08x\n", g_fn_hud_ammo_expand);
        }
        if (!g_hud_ammo_cmp_installed &&
            try_install_one_hle(g_fn_hud_ammo_compact, "riseaim:hud_ammo_cmp", hud_ammo_compact_hook, &g_hud_ammo_cmp_installed)) {
            riseaim_log("[riseaim/preview] hud_ammo_cmp hook installed=1 fn=0x%08x\n", g_fn_hud_ammo_compact);
        }
    }
}

/* ---- Watcher thread: ini mtime reload + guest ammo hook + R10 polling/retry ---- */
static DWORD WINAPI reload_wheel_watcher(LPVOID unused) {
    (void)unused;
    uint64_t next_ini_poll = 0, next_hook_poll = 0;
    uint64_t prev_fps_tick = 0;
    uint64_t prev_fps_frame = 0;
    int prev_atk_a = keymap_is_down(KM_ATTACK_A);
    int prev_field_hbg = 0;

    while (!InterlockedCompareExchange(&g_stop, 0, 0)) {
        LONG work = InterlockedCompareExchange(&g_reload_work_active, 0, 0);
        Sleep(work ? 4 : 16);
        uint64_t tick = GetTickCount64();

        if (p_present_count) {
            uint64_t cur_fp = *p_present_count;
            if (!prev_fps_tick) {
                prev_fps_tick = tick;
                prev_fps_frame = cur_fp;
            } else if ((tick - prev_fps_tick) >= 250ull) {
                uint64_t dt = tick - prev_fps_tick;
                uint64_t df = (cur_fp >= prev_fps_frame) ? (cur_fp - prev_fps_frame) : 0ull;
                if (df > 0ull) {
                    long fps = (long)((df * 1000ull) / dt);
                    if (fps < 30L) fps = 30L;
                    if (fps > 300L) fps = 300L;
                    InterlockedExchange(&g_est_fps, fps);
                }
                prev_fps_tick = tick;
                prev_fps_frame = cur_fp;
            }
        }

        if (tick >= next_ini_poll) {
            keymap_poll_reload();
            pad_config_poll_reload();
            next_ini_poll = tick + 200ull;
        }

        if (!InterlockedCompareExchange(&g_enabled, 0, 0)) {
            prev_field_hbg = 0;
            continue;
        }

        /* This worker also resolves guest symbols when aim_strafe is off.
           Do not repeatedly try missing guest handlers every 2 ms. */
        if (tick >= next_hook_poll && sym_guest_state() >= 0 &&
            (!g_ammo_hook_installed || !g_ammo_sync_hook_installed ||
            !g_ammo_add_hook_installed || !g_pl_init_hook_installed ||
            !g_art_hook_installed ||
            (InterlockedCompareExchange(&g_preview_syms_state, 0, 0) >= 0 &&
             (!g_item_bar_hook_installed || !g_hud_item_exp_installed ||
              !g_hud_item_cmp_installed || !g_hud_ammo_exp_installed ||
              !g_hud_ammo_cmp_installed)))) {
            try_install_ammo_hook();
            next_hook_poll = tick + (sym_guest_state() == 0 ? 20ull : 1000ull);
        }
        if (sym_guest_state() != 1) continue;

        uint32_t pl = read_local_player();
        const char *ctx = p_input_view_context ? p_input_view_context() : NULL;
        int now_field_hbg = (pl != 0u && ctx && strcmp(ctx, "FIELD") == 0 &&
                             p_input_view_weapon && p_input_view_weapon() == 4);
        if (prev_field_hbg && !now_field_hbg) {
            InterlockedExchange(&g_ammo_reset_req, 1);
            preview_clear_state();
        }
        prev_field_hbg = now_field_hbg;
        if (InterlockedCompareExchange(&g_reload_work_active, 0, 0)) {
            uint16_t act_st = pl ? G_LD16(pl + PL_ACT_ST) : 0;
            uint16_t act_no = pl ? G_LD16(pl + PL_ACT_NO) : 0;
            uint8_t drawn = pl ? G_LD8(pl + PL_DRAWN) : 0;
            uint8_t ammo_cur = pl ? G_LD8(pl + PL_AMMO_CUR) : 0;
            int entered_reload = (act_st == ACT_ST_WEAPON && act_no == ACT_NO_RELOAD);
            int siege_select = is_siege_ammo_select(pl, act_st, act_no);

            AcquireSRWLockExclusive(&g_reload_lock);
            if (g_win_until) {
                if (entered_reload || siege_select || ammo_cur > 0 || (p_present_count && *p_present_count >= g_win_until)) {
                    if (acthook_installed()) acthook_window(0, 0);
                    g_win_until = 0;
                }
            }
            if (g_retry_until && p_present_count && *p_present_count >= g_retry_at_frame) {
                if (entered_reload || siege_select || ammo_cur > 0 || !drawn || tick > g_retry_until ||
                    g_retries >= 2 || !hunt_hbg_ready() ||
                    (!g_retry_from_sdl && !foreground_is_this_process()) || !p_act_inject) {
                    g_retry_until = 0;
                } else {
                    g_retries++;
                    uint64_t fp = *p_present_count;
                    unsigned win = calc_reload_frames();
                    if (acthook_installed()) {
                        acthook_window(fp, fp + (uint64_t)win);
                        g_win_until = fp + (uint64_t)win;
                    }
                    p_act_inject(ACTHOOK_ATTACK_X, win, fp);
                    g_retry_at_frame = fp + (uint64_t)win + 1ull;
                }
            }
            InterlockedExchange(&g_reload_work_active, (g_win_until || g_retry_until) ? 1L : 0L);
            ReleaseSRWLockExclusive(&g_reload_lock);
        }

        int atk_a = keymap_is_down(KM_ATTACK_A);
        int rising = atk_a && !prev_atk_a;
        prev_atk_a = atk_a;
        if (rising) {
            try_auto_reload(0);
        }
    }
    return 0;
}

void reload_wheel_start(const char *module_dir, int enabled) {
    LONG siege_fix = 1;
    LONG ammo_persist = 1;
    if (module_dir && module_dir[0]) {
        char ini_path[MAX_PATH];
        int n = snprintf(ini_path, sizeof ini_path, "%s\\rise_aim.ini", module_dir);
        if (n > 0 && n < (int)sizeof ini_path) {
            UINT val = GetPrivateProfileIntA("RiseAim", "siege_select_fix", 1, ini_path);
            siege_fix = val ? 1 : 0;
            UINT ap = GetPrivateProfileIntA("RiseAim", "ammo_persist", 1, ini_path);
            ammo_persist = ap ? 1 : 0;
        }
    }
    InterlockedExchange(&g_siege_select_fix, siege_fix);
    InterlockedExchange(&g_ammo_persist, ammo_persist);
    InterlockedExchange(&g_ammo_reset_req, 1);
    riseaim_log("[riseaim/reload] siege_select_fix=%ld ammo_persist=%ld\n", siege_fix, ammo_persist);

    HMODULE exe = GetModuleHandleA(NULL);
    p_act_inject = (fn_act_inject)GetProcAddress(exe, "act_inject");
    p_input_view_context = (fn_input_view_context)GetProcAddress(exe, "input_view_context");
    p_input_view_weapon = (fn_input_view_weapon)GetProcAddress(exe, "input_view_weapon");
    p_hunt_menu_open = (fn_bool_void)GetProcAddress(exe, "input_view_hunt_menu_open");
    p_menuptr_open = (fn_bool_void)GetProcAddress(exe, "menuptr_open");
    p_chat_active = (fn_bool_void)GetProcAddress(exe, "chat_active");
    p_mouse_free = (fn_bool_void)GetProcAddress(exe, "host_input_mouse_free");
    p_textinput_active = (fn_bool_void)GetProcAddress(exe, "textinput_active");
    p_itembar_scroll = (fn_itembar_scroll)GetProcAddress(exe, "itembar_scroll");
    p_dispatch_lookup = (fn_dispatch_lookup)GetProcAddress(exe, "dispatch_lookup");
    p_hle_register = (fn_hle_register)GetProcAddress(exe, "hle_register");
    p_fnhook_set_outer = (fn_fnhook_set_outer)GetProcAddress(exe, "fnhook_set_outer");
    p_fnhook_call_next = (fn_fnhook_call_next)GetProcAddress(exe, "fnhook_call_next");
    p_guest_call = (fn_guest_call)GetProcAddress(exe, "guest_call");
    p_present_count = (volatile uint64_t *)GetProcAddress(exe, "g_present_count");

    InterlockedExchange(&g_enabled, enabled ? 1 : 0);
    InterlockedExchange(&g_stop, 0);

    if (enabled) {
        install_hie_hook();
        install_ibs_hook();
    } else {
        riseaim_log("[riseaim/reload] ProbeOnly=1, read-only (reload & wheel disabled)\n");
    }

    g_thread = CreateThread(NULL, 0, reload_wheel_watcher, NULL, 0, NULL);
    if (!g_thread) {
        riseaim_log("[riseaim/reload] watcher thread failed err=%lu\n",
                    (unsigned long)GetLastError());
    }
}

void reload_wheel_stop(void) {
    InterlockedExchange(&g_enabled, 0);
    InterlockedExchange(&g_stop, 1);
    InterlockedExchange(&g_pad_art_req, 0);
    preview_clear_state();
    if (g_thread) {
        WaitForSingleObject(g_thread, INFINITE);
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    if (p_fnhook_set_outer) {
        if (InterlockedExchange(&g_ammo_hook_installed, 0)) p_fnhook_set_outer(FN_AMMO_BAR, 0);
        if (InterlockedExchange(&g_ammo_sync_hook_installed, 0)) p_fnhook_set_outer(FN_AMMO_SYNC, 0);
        if (InterlockedExchange(&g_ammo_add_hook_installed, 0)) p_fnhook_set_outer(FN_AMMO_ADD, 0);
        if (InterlockedExchange(&g_pl_init_hook_installed, 0)) p_fnhook_set_outer(FN_PLAYER_INIT, 0);
        if (InterlockedExchange(&g_art_hook_installed, 0)) p_fnhook_set_outer(FN_ART_HOOK, 0);
        if (InterlockedExchange(&g_item_bar_hook_installed, 0) && g_fn_item_bar)
            p_fnhook_set_outer(g_fn_item_bar, 0);
        if (InterlockedExchange(&g_hud_item_exp_installed, 0) && g_fn_hud_item_expand)
            p_fnhook_set_outer(g_fn_hud_item_expand, 0);
        if (InterlockedExchange(&g_hud_item_cmp_installed, 0) && g_fn_hud_item_compact)
            p_fnhook_set_outer(g_fn_hud_item_compact, 0);
        if (InterlockedExchange(&g_hud_ammo_exp_installed, 0) && g_fn_hud_ammo_expand)
            p_fnhook_set_outer(g_fn_hud_ammo_expand, 0);
        if (InterlockedExchange(&g_hud_ammo_cmp_installed, 0) && g_fn_hud_ammo_compact)
            p_fnhook_set_outer(g_fn_hud_ammo_compact, 0);
    }
    remove_ibs_hook();
    remove_hie_hook();
    Sleep(30);
}
