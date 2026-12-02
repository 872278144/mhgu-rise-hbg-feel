#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "act_hook.h"
#include "keymap.h"
#include "leftdraw_fast.h"
#include "pad_config.h"

extern void riseaim_log(const char *fmt, ...);

/* ---- Guest address space & 0.20.3 verified offsets ---- */
#define GUEST_BASE_U64 0x10000000000ull
#define G2H_PTR(a)     ((void *)(uintptr_t)(GUEST_BASE_U64 + (uint32_t)(a)))
#define G_LD8(a)       (*(const volatile uint8_t *)G2H_PTR(a))
#define G_LD16(a)      (*(const volatile uint16_t *)G2H_PTR(a))
#define G_LD32(a)      (*(const volatile uint32_t *)G2H_PTR(a))
#define G_ST8(a, v)    (*(volatile uint8_t *)G2H_PTR(a) = (uint8_t)(v))
#define G_ST32(a, v)   (*(volatile uint32_t *)G2H_PTR(a) = (uint32_t)(v))

#define G_SPLAYER_PTR    0x01A85B58u
#define G_CONFIG_PTR     0x01A8CA48u
#define G_ITEM_TABLE_PTR 0x01A38D80u
#define G_QUEST_PTR      0x01A38D28u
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
#define PL_BAR_MODE      0x329Au
#define PL_STATE_FLAGS   0x2770u
#define STATE_SIEGE_AMMO_SELECT 0x00100000u

#define FN_BG_AMMO_CAP   0x002E1108u
#define FN_BG_AMMO_ENTRY 0x002E19B8u
#define FN_AMMO_IID_TO_AID 0x004793A4u
#define FN_PL_CAN_AMMO   0x0047C7ECu
#define FN_PL_NO_INPUT   0x0047ECCCu
#define PL_NO_INPUT_LR   0x004A7B80u
#define FN_REQ_CLEAR     0x00485EC4u
#define REQ_CLEAR_WIPE_LR 0x0047EE08u
#define FN_AMMO_GET_SLOT 0x00487FECu
#define FN_PLAYER_INIT   0x0049A498u
#define FN_AMMO_ADD      0x004AD4F4u
#define FN_AMMO_BAR      0x004FE318u
#define FN_AMMO_NEXT     0x004FE6FCu
#define FN_AMMO_SYNC     0x004FEC70u
#define FN_AMMO_POUCH_CNT 0x004FFBA0u
#define FN_QUEST_STATE   0x005A5ED0u
#define VF_BAR_OPEN      0x25Cu
#define VF_AMMO_BUSY     0x5D0u

#define AMMO_POUCH_SLOTS_MAX 49u
#define AMMO_ENTRY_CAP       64u
#define AMMO_CLIP_HARD_CAP   13u

#define ACT_ST_WEAPON  0x10u
#define ACT_NO_RELOAD  0x01u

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
typedef int (*fn_fnhook_set_outer)(uint32_t addr, uint32_t detour);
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
static volatile LONG g_pl_no_input_hook_installed;
static volatile LONG g_req_clear_hook_installed;
static volatile LONG g_art_hook_mismatch_logged;
static volatile LONG g_pad_art_req;
static uint32_t g_art_wiped_pl;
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

/* host_input_event detour state */
static fn_host_input_event g_hie_trampoline;
static unsigned char *g_hie_target;
static unsigned char g_hie_saved[21];
static volatile LONG g_hie_installed;

/* itembar_scroll detour state */
static fn_itembar_scroll g_ibs_trampoline;
static unsigned char *g_ibs_target;
static unsigned char g_ibs_saved[16];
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

static void req_clear_hook(CpuPrefix *c) {
    if (c->r[14] == REQ_CLEAR_WIPE_LR) {
        g_art_wiped_pl = c->r[0];
    }
    p_fnhook_call_next(c, FN_REQ_CLEAR);
}

static void pl_no_input_hook(CpuPrefix *c) {
    uint32_t pl = c->r[0];
    uint32_t lr = c->r[14];
    g_art_wiped_pl = 0u;
    p_fnhook_call_next(c, FN_PL_NO_INPUT);
    if (lr != PL_NO_INPUT_LR) return;
    if (!InterlockedCompareExchange(&g_enabled, 0, 0)) return;
    if (!p_input_view_context || !p_input_view_weapon) return;
    const char *ctx = p_input_view_context();
    if (!ctx || strcmp(ctx, "FIELD") != 0 || p_input_view_weapon() != 4) return;
    if (!sane_guest(pl) || pl != read_local_player()) return;
    uint32_t req = (uint32_t)InterlockedExchange(&g_pad_art_req, 0) & 7u;
    if (!req || g_art_wiped_pl == pl) return;
    uint32_t qptr = guest_readable_rw(G_QUEST_PTR, 4) ? G_LD32(G_QUEST_PTR) : 0u;
    uint32_t q = (sane_guest_data(qptr, 3u) && guest_readable_rw(qptr, 4)) ? G_LD32(qptr) : 0u;
    if (sane_guest(q) && call_guest4(c, FN_QUEST_STATE, q, 5u, 0u, 0u) == 1u) return;
    uint32_t next_req = G_LD32(pl + PL_ART_REQ) | req;
    G_ST32(pl + PL_ART_REQ, next_req);
    riseaim_log("[riseaim/pad] art_req_applied pl=0x%08x req=0x%x pl_art_req=0x%x\n",
                pl, req, next_req);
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
        if (vk_matches_sdl_mouse(keymap_vk(KM_ATTACK_A), btn)) {
            if (try_auto_reload(1)) return;
            leftdraw_fast_on_sdl_attack_a(1);
        }
    } else if (type == SDL_EVENT_MOUSE_BUTTON_UP_ID) {
        uint8_t btn = *(const uint8_t *)(bytes + 0x18);
        if (vk_matches_sdl_mouse(keymap_vk(KM_ATTACK_A), btn)) {
            leftdraw_fast_on_sdl_attack_a(0);
        }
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
static const unsigned char k_hie_head[13] = {
    0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, /* push r15,r14,rsi,rdi,rbp,rbx */
    0xB8, 0xC8, 0x21, 0x00, 0x00                    /* mov eax, 0x21c8 */
};

static int install_hie_hook(void) {
    if (g_hie_installed) return 1;
    HMODULE exe = GetModuleHandleA(NULL);
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "host_input_event");
    if (!target) {
        riseaim_log("[riseaim/wheel] skip: host_input_event missing\n");
        return 0;
    }
    if (memcmp(target, k_hie_head, 13) != 0 ||
        target[13] != 0xE8 ||
        target[18] != 0x48 || target[19] != 0x29 || target[20] != 0xC4) {
        riseaim_log("[riseaim/wheel] skip: host_input_event prologue differs\n");
        return 0;
    }

    int32_t rel = 0;
    memcpy(&rel, target + 14, 4);
    uint64_t abs_chkstk = (uint64_t)(uintptr_t)(target + 18 + rel);
    uint64_t abs_resume = (uint64_t)(uintptr_t)(target + 21);

    unsigned char *tramp = (unsigned char *)VirtualAlloc(
        NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) {
        riseaim_log("[riseaim/wheel] skip: VirtualAlloc failed\n");
        return 0;
    }

    memcpy(tramp, k_hie_head, 13);
    tramp[13] = 0xFF; tramp[14] = 0x15;
    tramp[15] = 0x0D; tramp[16] = 0x00; tramp[17] = 0x00; tramp[18] = 0x00;
    tramp[19] = 0x48; tramp[20] = 0x29; tramp[21] = 0xC4;
    tramp[22] = 0xFF; tramp[23] = 0x25;
    tramp[24] = 0x0C; tramp[25] = 0x00; tramp[26] = 0x00; tramp[27] = 0x00;
    tramp[28] = tramp[29] = tramp[30] = tramp[31] = 0x90;
    memcpy(tramp + 32, &abs_chkstk, 8);
    memcpy(tramp + 40, &abs_resume, 8);

    unsigned char patch[21];
    uint64_t abs_hook = (uint64_t)(uintptr_t)hooked_host_input_event;
    patch[0] = 0xFF; patch[1] = 0x25;
    patch[2] = patch[3] = patch[4] = patch[5] = 0x00;
    memcpy(patch + 6, &abs_hook, 8);
    memset(patch + 14, 0x90, 7);

    DWORD old = 0, ignore = 0;
    if (!VirtualProtect(target, 21, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        riseaim_log("[riseaim/wheel] skip: VirtualProtect failed err=%lu\n",
                    (unsigned long)GetLastError());
        return 0;
    }

    memcpy(g_hie_saved, target, 21);
    g_hie_target = target;
    g_hie_trampoline = (fn_host_input_event)(void *)tramp;
    memcpy(target, patch, 21);
    VirtualProtect(target, 21, old, &ignore);
    FlushInstructionCache(GetCurrentProcess(), target, 21);
    g_hie_installed = 1;
    riseaim_log("[riseaim/wheel] host_input_event hook installed=%p\n", (void *)target);
    return 1;
}

static void remove_hie_hook(void) {
    if (!g_hie_installed || !g_hie_target) return;
    DWORD old = 0, ignore = 0;
    if (VirtualProtect(g_hie_target, 21, PAGE_EXECUTE_READWRITE, &old)) {
        memcpy(g_hie_target, g_hie_saved, 21);
        VirtualProtect(g_hie_target, 21, old, &ignore);
        FlushInstructionCache(GetCurrentProcess(), g_hie_target, 21);
    }
    g_hie_installed = 0;
}

static const unsigned char k_ibs_head[9] = {
    0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, /* push rsi; push rdi; sub rsp, 0x28 */
    0x48, 0x8B, 0x3D                    /* mov rdi, [rip+disp32] */
};

static int install_ibs_hook(void) {
    if (g_ibs_installed) return 1;
    HMODULE exe = GetModuleHandleA(NULL);
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "itembar_scroll");
    if (!target) {
        riseaim_log("[riseaim/wheel] skip: itembar_scroll missing\n");
        return 0;
    }
    if (memcmp(target, k_ibs_head, 9) != 0 ||
        target[13] != 0x48 || target[14] != 0x85 || target[15] != 0xFF) {
        riseaim_log("[riseaim/wheel] skip: itembar_scroll prologue differs\n");
        return 0;
    }

    int32_t disp = 0;
    memcpy(&disp, target + 9, 4);
    uint64_t abs_seen_ptr = (uint64_t)(uintptr_t)(target + 13 + disp);
    uint64_t abs_resume = (uint64_t)(uintptr_t)(target + 16);

    unsigned char *tramp = (unsigned char *)VirtualAlloc(
        NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) {
        riseaim_log("[riseaim/wheel] skip: itembar_scroll VirtualAlloc failed\n");
        return 0;
    }

    /* 0x00..0x05: push rsi; push rdi; sub rsp, 0x28 */
    memcpy(tramp, k_ibs_head, 6);
    /* 0x06..0x0F: movabs rdi, abs_seen_ptr */
    tramp[6] = 0x48; tramp[7] = 0xBF;
    memcpy(tramp + 8, &abs_seen_ptr, 8);
    /* 0x10..0x12: mov rdi, [rdi] */
    tramp[16] = 0x48; tramp[17] = 0x8B; tramp[18] = 0x3F;
    /* 0x13..0x15: test rdi, rdi */
    tramp[19] = 0x48; tramp[20] = 0x85; tramp[21] = 0xFF;
    /* 0x16..0x1B: jmp qword ptr [rip + 0] */
    tramp[22] = 0xFF; tramp[23] = 0x25;
    tramp[24] = tramp[25] = tramp[26] = tramp[27] = 0x00;
    /* 0x1C..0x23: target + 16 */
    memcpy(tramp + 28, &abs_resume, 8);

    unsigned char patch[16];
    uint64_t abs_hook = (uint64_t)(uintptr_t)hooked_itembar_scroll;
    patch[0] = 0xFF; patch[1] = 0x25;
    patch[2] = patch[3] = patch[4] = patch[5] = 0x00;
    memcpy(patch + 6, &abs_hook, 8);
    patch[14] = patch[15] = 0x90;

    DWORD old = 0, ignore = 0;
    if (!VirtualProtect(target, 16, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        riseaim_log("[riseaim/wheel] skip: itembar_scroll VirtualProtect failed err=%lu\n",
                    (unsigned long)GetLastError());
        return 0;
    }

    memcpy(g_ibs_saved, target, 16);
    g_ibs_target = target;
    g_ibs_trampoline = (fn_itembar_scroll)(void *)tramp;
    memcpy(target, patch, 16);
    VirtualProtect(target, 16, old, &ignore);
    FlushInstructionCache(GetCurrentProcess(), target, 16);
    g_ibs_installed = 1;
    riseaim_log("[riseaim/wheel] itembar_scroll hook installed=%p\n", (void *)target);
    return 1;
}

static void remove_ibs_hook(void) {
    if (!g_ibs_installed || !g_ibs_target) return;
    DWORD old = 0, ignore = 0;
    if (VirtualProtect(g_ibs_target, 16, PAGE_EXECUTE_READWRITE, &old)) {
        memcpy(g_ibs_target, g_ibs_saved, 16);
        VirtualProtect(g_ibs_target, 16, old, &ignore);
        FlushInstructionCache(GetCurrentProcess(), g_ibs_target, 16);
    }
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
    if ((!g_req_clear_hook_installed || !g_pl_no_input_hook_installed) &&
        guest_readable_rw(FN_PL_NO_INPUT, 4) && guest_readable_rw(FN_REQ_CLEAR, 4)) {
        uint32_t w_no_in = G_LD32(FN_PL_NO_INPUT);
        uint32_t w_req_clr = G_LD32(FN_REQ_CLEAR);
        if (w_no_in == 0xE92D4830u && w_req_clr == 0xE1A022A1u) {
            if (!g_req_clear_hook_installed &&
                try_install_one_hle(FN_REQ_CLEAR, "riseaim:req_clear", req_clear_hook, &g_req_clear_hook_installed)) {
                riseaim_log("[riseaim/pad] req_clear hook installed=1\n");
            }
            if (!g_pl_no_input_hook_installed &&
                try_install_one_hle(FN_PL_NO_INPUT, "riseaim:pl_no_input", pl_no_input_hook, &g_pl_no_input_hook_installed)) {
                riseaim_log("[riseaim/pad] pl_no_input hook installed=1\n");
            }
        } else if (w_no_in != 0u && w_req_clr != 0u &&
                   !InterlockedExchange(&g_art_hook_mismatch_logged, 1)) {
            riseaim_log("[riseaim/pad] ERROR art hook prologue mismatch: pl_no_input=0x%08x req_clear=0x%08x\n",
                        w_no_in, w_req_clr);
        }
    }
}

/* ---- Watcher thread: ini mtime reload + guest ammo hook + R10 polling/retry ---- */
static DWORD WINAPI reload_wheel_watcher(LPVOID unused) {
    (void)unused;
    uint64_t next_ini_poll = 0;
    uint64_t prev_fps_tick = 0;
    uint64_t prev_fps_frame = 0;
    int prev_atk_a = keymap_is_down(KM_ATTACK_A);
    int prev_field_hbg = 0;

    while (!InterlockedCompareExchange(&g_stop, 0, 0)) {
        Sleep(2);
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

        if (!g_ammo_hook_installed || !g_ammo_sync_hook_installed ||
            !g_ammo_add_hook_installed || !g_pl_init_hook_installed ||
            !g_req_clear_hook_installed || !g_pl_no_input_hook_installed) {
            try_install_ammo_hook();
        }

        uint32_t pl = read_local_player();
        const char *ctx = p_input_view_context ? p_input_view_context() : NULL;
        int now_field_hbg = (pl != 0u && ctx && strcmp(ctx, "FIELD") == 0 &&
                             p_input_view_weapon && p_input_view_weapon() == 4);
        if (prev_field_hbg && !now_field_hbg) {
            InterlockedExchange(&g_ammo_reset_req, 1);
        }
        prev_field_hbg = now_field_hbg;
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
        ReleaseSRWLockExclusive(&g_reload_lock);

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
    if (g_thread) {
        WaitForSingleObject(g_thread, 1500);
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    if (p_fnhook_set_outer) {
        if (InterlockedExchange(&g_pl_no_input_hook_installed, 0)) p_fnhook_set_outer(FN_PL_NO_INPUT, 0);
        if (InterlockedExchange(&g_req_clear_hook_installed, 0)) p_fnhook_set_outer(FN_REQ_CLEAR, 0);
    }
    remove_ibs_hook();
    remove_hie_hook();
    Sleep(30);
}
