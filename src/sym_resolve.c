#include "sym_resolve.h"
#include "act_hook.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GUEST_BASE_U64 0x10000000000ull
#define GUEST_TEXT_BASE 0x00200000u
#define GUEST_TEXT_SIZE 0x013F1DECu
#define GUEST_DATA_BASE 0x0192F000u
#define GUEST_DATA_SIZE 0x0011BD78u

#define G_PTR(a) ((uintptr_t)(GUEST_BASE_U64 + (uint32_t)(a)))
#define G_RD32(a) (*(const volatile uint32_t *)G_PTR(a))

RiseAimGuestSyms g_riseaim_syms = {
    .hbg_reticle_mode = 0x0138BB1Cu,
    .hbg_muzzle_pos   = 0x013891FCu,
    .hbg_aim_act      = 0x0138B238u,
    .camera_stick     = 0x002255CCu,
    .aim_camera       = 0x00226E84u,
    .stick_heading    = 0x0047F678u,
    .aim_turn         = 0x004A1738u,
    .set_action       = 0x004831E0u,
    .set_action_vt    = 0x004AB670u,
    .root_motion      = 0x0073A5BCu,
    .anim_motion      = 0x00B54A68u,
    .body_turn        = 0x004807A0u,
    .fn_ammo_bar      = 0x004FE318u,
    .fn_ammo_sync     = 0x004FEC70u,
    .fn_ammo_add      = 0x004AD4F4u,
    .fn_player_init   = 0x0049A498u,
    .fn_pl_no_input   = 0x0047ECCCu,
    .fn_req_clear     = 0x00485EC4u,
    .fn_art_hook      = 0x0047EBBCu,
    .fn_art_ready     = 0x004A26C8u,
    .game_ctx         = 0x01A8CA48u,
    .players          = 0x01A85B58u,
    .options          = 0x01A97F78u,
    .quest            = 0x01A38D28u,
};

RiseAimMousecamBind g_riseaim_mousecam;

static SRWLOCK g_sym_lock = SRWLOCK_INIT;
static char g_effective_port[64] = "0.20.3";
static bool g_port_known = true;
static bool g_port_accepted = true;
static volatile LONG g_guest_state = 0; /* 0 = pending, 1 = ok, -1 = failed */

static const char *const k_known_ports[] = {
    "0.20.3", "0.20.4", "0.20.5", "0.20.6", "0.20.7",
    "0.20.8", "0.20.9", "0.21.0", "0.21.1", "0.21.2",
    "0.21.3", "0.21.4", "0.21.5", "0.21.6", "0.21.7", "0.21.8",
    "0.22.0", "0.22.1", "0.22.2", "0.22.3", "0.22.4",
    "0.23.0", "0.23.1", "0.23.2", "0.23.3", "0.23.4"
};

bool sym_is_known_port(const char *ver) {
    if (!ver || !ver[0]) return false;
    for (size_t i = 0; i < sizeof(k_known_ports) / sizeof(k_known_ports[0]); i++) {
        /* A commit after a tag is not the release itself. */
        if (strcmp(ver, k_known_ports[i]) == 0) return true;
    }
    return false;
}

const char *sym_effective_port(void) { return g_effective_port; }
bool sym_port_is_known(void) { return g_port_known; }
bool sym_port_accepted(void) {
    return g_port_accepted && InterlockedCompareExchange(&g_guest_state, 0, 0) >= 0;
}
int sym_guest_state(void) { return (int)InterlockedCompareExchange(&g_guest_state, 0, 0); }

void sym_reset_for_test(void) {
    AcquireSRWLockExclusive(&g_sym_lock);
    InterlockedExchange(&g_guest_state, 0);
    g_port_known = true;
    g_port_accepted = true;
    snprintf(g_effective_port, sizeof(g_effective_port), "0.20.3");
    memset(&g_riseaim_mousecam, 0, sizeof(g_riseaim_mousecam));
    ReleaseSRWLockExclusive(&g_sym_lock);
}

/* New actions may be appended, but reordering existing bits or changing
 * the number of weapon variants would corrupt the ActSnap prefix. */
bool sym_check_input_layout(SymNameFn action, SymNameFn weapon, SymLogFn log_fn) {
    static const struct { int id; const char *name; } expected[] = {
        {ACTHOOK_DODGE, "Dodge"}, {ACTHOOK_DASH, "Dash"},
        {ACTHOOK_ATTACK_X, "AttackX"}, {ACTHOOK_ATTACK_A, "AttackA"},
        {ACTHOOK_ITEM_USE, "ItemUse"}, {ACTHOOK_CHORD_XA, "ChordXA"},
        {ACTHOOK_MENU_CONFIRM, "MenuConfirm"}, {ACTHOOK_MENU_CANCEL, "MenuCancel"},
        {ACTHOOK_INTERACT, "Interact"}, {ACTHOOK_FIELD_L, "FieldL"},
        {ACTHOOK_FIELD_ZL, "FieldZL"}, {ACTHOOK_FIELD_ZR, "FieldZR"},
        {ACTHOOK_CROSS_UP, "CrossUp"}, {ACTHOOK_CROSS_DOWN, "CrossDown"},
        {ACTHOOK_CROSS_LEFT, "CrossLeft"}, {ACTHOOK_CROSS_RIGHT, "CrossRight"},
        {ACTHOOK_FIELD_L3, "FieldL3"}, {ACTHOOK_FIELD_R3, "FieldR3"},
        {ACTHOOK_PAUSE, "Pause"}, {ACTHOOK_MAP, "Map"},
        {ACTHOOK_WEAPON_R, "WeaponR"}, {ACTHOOK_CROUCH, "Crouch"},
        {ACTHOOK_ITEMBAR_RIGHT, "ItemBarRight"}, {ACTHOOK_ITEMBAR_LEFT, "ItemBarLeft"},
        {ACTHOOK_TOWN_INTERACT, "TownInteract"}, {ACTHOOK_TOWN_CANCEL, "TownCancel"},
        {ACTHOOK_ART1, "HunterArt1"}, {ACTHOOK_ART2, "HunterArt2"},
        {ACTHOOK_ART3, "HunterArt3"}, {ACTHOOK_OPEN_TALK, "OpenTalk"}
    };
    if (action && weapon) {
        const char *hbg = weapon(ACTHOOK_HBG_VAR - 1);
        const char *last = weapon(ACTHOOK_VARS - 2);
        const char *extra = weapon(ACTHOOK_VARS - 1);
        const char *overflow = action(64);
        if (hbg && !strcmp(hbg, "HBG") && last && !strcmp(last, "Prowler") && extra && !extra[0] &&
            overflow && !overflow[0]) {
            for (size_t i = 0; i < sizeof expected / sizeof *expected; ++i) {
                const char *actual = action(expected[i].id);
                if (!actual || strcmp(actual, expected[i].name)) {
                    if (log_fn) log_fn("[riseaim/sym] incompatible action id=%d expected=%s\n",
                                       expected[i].id, expected[i].name);
                    return false;
                }
            }
            return true;
        }
    }
    if (log_fn) log_fn("[riseaim/sym] incompatible host input layout or missing name exports\n");
    return false;
}

bool sym_init_port(const char *host_port_version, const char *ini_path, SymLogFn log_fn) {
    const char *raw = (host_port_version && host_port_version[0]) ? host_port_version : "unknown";
    char ov[64] = "";
    DWORD env_len = GetEnvironmentVariableA("MHGU_RISEAIM_PORT_OVERRIDE", ov, sizeof(ov));
    if ((!env_len || env_len >= sizeof(ov)) && ini_path && ini_path[0]) {
        GetPrivateProfileStringA("RiseAim", "port_version_override", "", ov, sizeof(ov), ini_path);
    }

    AcquireSRWLockExclusive(&g_sym_lock);
    if (ov[0]) {
        snprintf(g_effective_port, sizeof(g_effective_port), "%s", ov);
        if (log_fn) {
            log_fn("[riseaim] port_version override: host=%s effective=%s\n", raw, g_effective_port);
        }
    } else {
        snprintf(g_effective_port, sizeof(g_effective_port), "%s", raw);
    }
    /* A diagnostic override must never turn an untested binary into a trusted one. */
    g_port_known = sym_is_known_port(raw) && strcmp(raw, g_effective_port) == 0;
    InterlockedExchange(&g_guest_state, 0);

    HMODULE exe = GetModuleHandleA(NULL);
    static const char *const k_req_exports[] = {
        "input_view_weapon",
        "input_view_context",
        "guest_call",
        "dispatch_lookup",
        "hle_register",
        "fnhook_set_outer",
        "fnhook_call_next",
        "input_get",
        "g_present_count",
    };
    bool exports_ok = true;
    for (size_t i = 0; i < sizeof(k_req_exports) / sizeof(k_req_exports[0]); i++) {
        if (!GetProcAddress(exe, k_req_exports[i])) {
            exports_ok = false;
            if (log_fn) {
                log_fn("[riseaim/sym] FAIL sym=export:%s scans=1 candidates=0 port=%s\n",
                       k_req_exports[i], g_effective_port);
            }
        }
    }

    if (exports_ok) {
        exports_ok = sym_check_input_layout((SymNameFn)GetProcAddress(exe, "act_name"),
                                            (SymNameFn)GetProcAddress(exe, "act_weapon_name"), log_fn);
    }
    g_port_accepted = exports_ok;
    if (log_fn) {
        if (g_port_known) {
            log_fn("[riseaim/sym] port=%s known=1 profile=0.20.3..0.23.4 exports_ok=%d\n",
                   g_effective_port, exports_ok ? 1 : 0);
        } else {
            log_fn("[riseaim/sym] port=%s known=0 (unknown port, attempting signature scan) exports_ok=%d\n",
                   g_effective_port, exports_ok ? 1 : 0);
        }
    }
    ReleaseSRWLockExclusive(&g_sym_lock);
    return exports_ok;
}

/* ---- Guest ARM32 signature definitions ---- */

typedef enum GuestSigKind {
    GSIG_FUNC_DIRECT = 0, /* resolved addr = matched site VA */
    GSIG_PCREL_GOT_DEREF, /* LDR R0,[PC,#imm12]; ... LDR/ADD PC at +pc_off -> *(got_slot) */
    GSIG_PCREL_SLOT       /* LDR R0,[PC,#imm12]; ... LDR/ADD PC at +pc_off -> slot VA */
} GuestSigKind;

typedef struct GuestSigSpec {
    SymGuestId id;
    const char *name;
    GuestSigKind kind;
    uint32_t table_addr_0203;
    uint32_t table_addr_0211;
    uint32_t pc_off;
    uint32_t nwords;
    uint32_t mask0; /* 0xFFFFFFFF for exact, 0xFFFFF000 for LDR imm12 wildcard */
    const uint32_t *words;
} GuestSigSpec;

static const uint32_t k_sig_hbg_reticle_mode[] = {
    0xe92d4830u, 0xe1a05000u, 0xebc45825u, 0xe3a04001u
};
static const uint32_t k_sig_hbg_muzzle_pos[] = {
    0xe92d4ff0u, 0xe24dd004u, 0xed2d8b0cu, 0xe1a04001u
};
static const uint32_t k_sig_hbg_aim_act[] = {
    0xe92d4070u, 0xe24dd008u, 0xe1a04000u, 0xe1a05001u,
    0xe5d40005u, 0xe3500002u, 0x0a000042u, 0xe3500001u,
    0x0a00005du, 0xe3500000u, 0x1a0000a7u, 0xe1a00004u
};
static const uint32_t k_sig_camera_stick[] = {
    0xe92d4ff0u, 0xe24dd004u, 0xed2d8b04u, 0xe24dd028u, 0xe1a04000u, 0xe1a09001u
};
static const uint32_t k_sig_aim_camera[] = {
    0xe92d48f0u, 0xed2d8b10u, 0xe24dd010u, 0xe1a04000u,
    0xe594085cu, 0xe5901000u, 0xe59111c4u, 0xe12fff31u
};
static const uint32_t k_sig_stick_heading[] = {
    0xe92d4010u, 0xe1a04000u, 0xe5940000u, 0xe590128cu,
    0xe1a00004u, 0xe12fff31u, 0xe3500001u, 0x1a000004u,
    0xe5940000u, 0xe5901290u, 0xe1a00004u, 0xe12fff31u,
    0xea000014u, 0xe59f006cu
};
static const uint32_t k_sig_aim_turn[] = {
    0xe92d4830u, 0xe1a04000u, 0xe3510006u, 0x8a000080u
};
static const uint32_t k_sig_set_action[] = {
    0xe92d4800u, 0xe3a0cc25u, 0xe1a0e000u, 0xe7bec00cu
};
static const uint32_t k_sig_set_action_vt[] = {
    0xe92d47f0u, 0xe24dd018u, 0xe1a04000u, 0xe3130040u
};
static const uint32_t k_sig_root_motion[] = {
    0xe92d4830u, 0xe28db008u, 0xed2d8b10u, 0xe24dd040u
};
static const uint32_t k_sig_anim_motion[] = {
    0xe92d4ff0u, 0xe24dd004u, 0xed2d8b10u, 0xe24dd060u, 0xe1a08000u, 0xe59804a4u
};
static const uint32_t k_sig_body_turn[] = {
    0xe30114a4u, 0xe7902001u, 0xe30114a8u, 0xe7901001u
};
static const uint32_t k_sig_fn_ammo_bar[] = {
    0xe92d41f0u, 0xe3a01001u, 0xe1a04000u, 0xebfdf930u
};
static const uint32_t k_sig_fn_ammo_sync[] = {
    0xe92d4ff0u, 0xe24dd004u, 0xe1a04000u, 0xebfdf413u
};
static const uint32_t k_sig_fn_ammo_add[] = {
    0xe3a02daeu, 0xe7b02002u, 0xe1d030b4u, 0xe6e11872u
};
static const uint32_t k_sig_fn_player_init[] = {
    0xe92d4ff0u, 0xe24dd00cu, 0xe1a0a000u, 0xe59f0784u
};
static const uint32_t k_sig_fn_pl_no_input[] = {
    0xe92d4830u, 0xe1a04000u, 0xe59f0180u, 0xe79f0000u
};
static const uint32_t k_sig_fn_req_clear[] = {
    0xe1a022a1u, 0xe201101fu, 0xe3a03001u, 0xe0800102u,
    0xe3012434u, 0xe7b02002u, 0xe1c21113u, 0xe5801000u
};
static const uint32_t k_sig_fn_art_hook[] = {
    0xe92d4070u, 0xe1a04000u, 0xe3a01001u, 0xe5940000u
};
static const uint32_t k_sig_fn_art_ready[] = {
    0xe92d4010u, 0xe1a04000u, 0xe3510002u, 0x8a000006u
};
static const uint32_t k_sig_game_ctx[] = {
    0xe59f0000u, 0xe79f0000u, 0xe5900000u, 0xeb0fdd48u, 0xe59f0018u, 0xe79f1000u
};
static const uint32_t k_sig_players[] = {
    0xe59f0000u, 0xe79f0000u, 0xe5900000u, 0xeb09bec2u, 0xe1a01000u, 0xe3510000u
};
static const uint32_t k_sig_options[] = {
    0xe59f0000u, 0xe3a01000u, 0xe79f0000u, 0xe5900000u, 0xe5e01974u, 0xe5c01003u
};
static const uint32_t k_sig_quest[] = {
    0xe59f0000u, 0xe79f0000u, 0xe5900000u, 0xeb0ea083u, 0xe3500000u, 0x1a000013u
};

static const GuestSigSpec k_guest_sigs[SYM_G_COUNT] = {
    {SYM_G_HBG_RETICLE_MODE, "HBG_RETICLE_MODE", GSIG_FUNC_DIRECT,    0x0138BB1Cu, 0x0138BB1Cu, 0,  4, 0xFFFFFFFFu, k_sig_hbg_reticle_mode},
    {SYM_G_HBG_MUZZLE_POS,   "HBG_MUZZLE_POS",   GSIG_FUNC_DIRECT,    0x013891FCu, 0x013891FCu, 0,  4, 0xFFFFFFFFu, k_sig_hbg_muzzle_pos},
    {SYM_G_HBG_AIM_ACT,      "HBG_AIM_ACT",      GSIG_FUNC_DIRECT,    0x0138B238u, 0x0138B238u, 0, 12, 0xFFFFFFFFu, k_sig_hbg_aim_act},
    {SYM_G_CAMERA_STICK,     "CAMERA_STICK",     GSIG_FUNC_DIRECT,    0x002255CCu, 0x002255CCu, 0,  6, 0xFFFFFFFFu, k_sig_camera_stick},
    {SYM_G_AIM_CAMERA,       "AIM_CAMERA",       GSIG_FUNC_DIRECT,    0x00226E84u, 0x00226E84u, 0,  8, 0xFFFFFFFFu, k_sig_aim_camera},
    {SYM_G_STICK_HEADING,    "STICK_HEADING",    GSIG_FUNC_DIRECT,    0x0047F678u, 0x0047F678u, 0, 14, 0xFFFFFFFFu, k_sig_stick_heading},
    {SYM_G_AIM_TURN,         "AIM_TURN",         GSIG_FUNC_DIRECT,    0x004A1738u, 0x004A1738u, 0,  4, 0xFFFFFFFFu, k_sig_aim_turn},
    {SYM_G_SET_ACTION,       "SET_ACTION",       GSIG_FUNC_DIRECT,    0x004831E0u, 0x004831E0u, 0,  4, 0xFFFFFFFFu, k_sig_set_action},
    {SYM_G_SET_ACTION_VT,    "SET_ACTION_VT",    GSIG_FUNC_DIRECT,    0x004AB670u, 0x004AB670u, 0,  4, 0xFFFFFFFFu, k_sig_set_action_vt},
    {SYM_G_ROOT_MOTION,      "ROOT_MOTION",      GSIG_FUNC_DIRECT,    0x0073A5BCu, 0x0073A5BCu, 0,  4, 0xFFFFFFFFu, k_sig_root_motion},
    {SYM_G_ANIM_MOTION,      "ANIM_MOTION",      GSIG_FUNC_DIRECT,    0x00B54A68u, 0x00B54A68u, 0,  6, 0xFFFFFFFFu, k_sig_anim_motion},
    {SYM_G_BODY_TURN,        "BODY_TURN",        GSIG_FUNC_DIRECT,    0x004807A0u, 0x004807A0u, 0,  4, 0xFFFFFFFFu, k_sig_body_turn},
    {SYM_G_FN_AMMO_BAR,      "FN_AMMO_BAR",      GSIG_FUNC_DIRECT,    0x004FE318u, 0x004FE318u, 0,  4, 0xFFFFFFFFu, k_sig_fn_ammo_bar},
    {SYM_G_FN_AMMO_SYNC,     "FN_AMMO_SYNC",     GSIG_FUNC_DIRECT,    0x004FEC70u, 0x004FEC70u, 0,  4, 0xFFFFFFFFu, k_sig_fn_ammo_sync},
    {SYM_G_FN_AMMO_ADD,      "FN_AMMO_ADD",      GSIG_FUNC_DIRECT,    0x004AD4F4u, 0x004AD4F4u, 0,  4, 0xFFFFFFFFu, k_sig_fn_ammo_add},
    {SYM_G_FN_PLAYER_INIT,   "FN_PLAYER_INIT",   GSIG_FUNC_DIRECT,    0x0049A498u, 0x0049A498u, 0,  4, 0xFFFFFFFFu, k_sig_fn_player_init},
    {SYM_G_FN_PL_NO_INPUT,   "FN_PL_NO_INPUT",   GSIG_FUNC_DIRECT,    0x0047ECCCu, 0x0047ECCCu, 0,  4, 0xFFFFFFFFu, k_sig_fn_pl_no_input},
    {SYM_G_FN_REQ_CLEAR,     "FN_REQ_CLEAR",     GSIG_FUNC_DIRECT,    0x00485EC4u, 0x00485EC4u, 0,  8, 0xFFFFFFFFu, k_sig_fn_req_clear},
    {SYM_G_FN_ART_HOOK,      "FN_ART_HOOK",      GSIG_FUNC_DIRECT,    0x0047EBBCu, 0x0047EBBCu, 0,  4, 0xFFFFFFFFu, k_sig_fn_art_hook},
    {SYM_G_FN_ART_READY,     "FN_ART_READY",     GSIG_FUNC_DIRECT,    0x004A26C8u, 0x004A26C8u, 0,  4, 0xFFFFFFFFu, k_sig_fn_art_ready},
    {SYM_G_GAME_CTX,         "game_ctx",         GSIG_PCREL_GOT_DEREF,0x01A8CA48u, 0x01A8CA48u, 4,  6, 0xFFFFF000u, k_sig_game_ctx},
    {SYM_G_PLAYERS,          "players",          GSIG_PCREL_GOT_DEREF,0x01A85B58u, 0x01A85B58u, 4,  6, 0xFFFFF000u, k_sig_players},
    {SYM_G_OPTIONS,          "options",          GSIG_PCREL_GOT_DEREF,0x01A97F78u, 0x01A97F78u, 8,  6, 0xFFFFF000u, k_sig_options},
    {SYM_G_QUEST,            "quest",            GSIG_PCREL_SLOT,     0x01A38D28u, 0x01A38D28u, 4,  6, 0xFFFFF000u, k_sig_quest},
};

static uint32_t *sym_field_ptr(RiseAimGuestSyms *s, SymGuestId id) {
    switch (id) {
    case SYM_G_HBG_RETICLE_MODE: return &s->hbg_reticle_mode;
    case SYM_G_HBG_MUZZLE_POS:   return &s->hbg_muzzle_pos;
    case SYM_G_HBG_AIM_ACT:      return &s->hbg_aim_act;
    case SYM_G_CAMERA_STICK:     return &s->camera_stick;
    case SYM_G_AIM_CAMERA:       return &s->aim_camera;
    case SYM_G_STICK_HEADING:    return &s->stick_heading;
    case SYM_G_AIM_TURN:         return &s->aim_turn;
    case SYM_G_SET_ACTION:       return &s->set_action;
    case SYM_G_SET_ACTION_VT:    return &s->set_action_vt;
    case SYM_G_ROOT_MOTION:      return &s->root_motion;
    case SYM_G_ANIM_MOTION:      return &s->anim_motion;
    case SYM_G_BODY_TURN:        return &s->body_turn;
    case SYM_G_FN_AMMO_BAR:      return &s->fn_ammo_bar;
    case SYM_G_FN_AMMO_SYNC:     return &s->fn_ammo_sync;
    case SYM_G_FN_AMMO_ADD:      return &s->fn_ammo_add;
    case SYM_G_FN_PLAYER_INIT:   return &s->fn_player_init;
    case SYM_G_FN_PL_NO_INPUT:   return &s->fn_pl_no_input;
    case SYM_G_FN_REQ_CLEAR:     return &s->fn_req_clear;
    case SYM_G_FN_ART_HOOK:      return &s->fn_art_hook;
    case SYM_G_FN_ART_READY:     return &s->fn_art_ready;
    case SYM_G_GAME_CTX:         return &s->game_ctx;
    case SYM_G_PLAYERS:          return &s->players;
    case SYM_G_OPTIONS:          return &s->options;
    case SYM_G_QUEST:            return &s->quest;
    default: return NULL;
    }
}

static bool read_buf_u32(const uint8_t *buf, uint32_t base, uint32_t size, uint32_t va, uint32_t *out) {
    if (!buf || va < base) return false;
    uint32_t off = va - base;
    if (size < 4u || off > size - 4u || (off & 3u) != 0u) return false;
    memcpy(out, buf + off, 4u);
    return true;
}

int sym_scan_guest_buffers(const uint8_t *text_buf, uint32_t text_base, uint32_t text_size,
                           const uint8_t *data_buf, uint32_t data_base, uint32_t data_size,
                           const char *port_ver, bool is_known,
                           RiseAimGuestSyms *out, SymLogFn log_fn) {
    if (!text_buf || text_size < 64u || !out) return -1;
    const uint32_t nwords = text_size / 4u;
    const uint32_t *w = (const uint32_t *)(const void *)text_buf;

    uint32_t cands[SYM_G_COUNT];
    uint32_t first_site[SYM_G_COUNT];
    memset(cands, 0, sizeof(cands));
    memset(first_site, 0, sizeof(first_site));

    /* Single fast pass across guest .text */
    for (uint32_t i = 0; i < nwords; i++) {
        uint32_t cur = w[i];
        /* Quick top-byte filter: all signatures start with 0xE9, 0xE3, 0xE5, or 0xE1 */
        uint32_t top = cur >> 24;
        if (top != 0xE9u && top != 0xE3u && top != 0xE5u && top != 0xE1u) continue;
        for (int s = 0; s < SYM_G_COUNT; s++) {
            const GuestSigSpec *sp = &k_guest_sigs[s];
            if ((cur & sp->mask0) != (sp->words[0] & sp->mask0)) continue;
            if (i + sp->nwords > nwords) continue;
            bool ok = true;
            for (uint32_t k = 1; k < sp->nwords; k++) {
                if (w[i + k] != sp->words[k]) {
                    ok = false;
                    break;
                }
            }
            if (ok) {
                if (cands[s] == 0) first_site[s] = text_base + i * 4u;
                cands[s]++;
            }
        }
    }

    out->sig_count = 0;
    out->table_count = 0;
    out->fail_count = 0;
    /* 0.21 and 0.22 target the same MHGU 1.4.0 layout. */
    bool use_0211_table = port_ver && strncmp(port_ver, "0.20.", 5) != 0;

    for (int s = 0; s < SYM_G_COUNT; s++) {
        const GuestSigSpec *sp = &k_guest_sigs[s];
        uint32_t resolved = 0u;
        SymSource src = SYM_SRC_NONE;

        if (cands[s] == 1u) {
            uint32_t site = first_site[s];
            if (sp->kind == GSIG_FUNC_DIRECT) {
                resolved = site;
                src = SYM_SRC_SIG;
            } else {
                uint32_t w0 = 0u, rel = 0u;
                if (read_buf_u32(text_buf, text_base, text_size, site, &w0)) {
                    uint32_t imm12 = w0 & 0xFFFu;
                    if (read_buf_u32(text_buf, text_base, text_size, site + 8u + imm12, &rel)) {
                        uint32_t slot = site + sp->pc_off + 8u + rel;
                        if (sp->kind == GSIG_PCREL_SLOT) {
                            uint32_t ignored;
                            if (!(slot & 3u) && read_buf_u32(data_buf, data_base, data_size, slot, &ignored)) {
                                resolved = slot;
                                src = SYM_SRC_SIG;
                            }
                        } else {
                            uint32_t target = 0u;
                            if (!(slot & 3u) && read_buf_u32(data_buf, data_base, data_size, slot, &target) &&
                                !(target & 3u) &&
                                target >= 0x0192F000u && target < 0x04000000u) {
                                resolved = target;
                                src = SYM_SRC_SIG;
                            }
                        }
                    }
                }
            }
        }

        if (src == SYM_SRC_NONE && is_known) {
            resolved = use_0211_table ? sp->table_addr_0211 : sp->table_addr_0203;
            src = SYM_SRC_TABLE;
        }

        out->meta[s].addr = resolved;
        out->meta[s].scans = 1u;
        out->meta[s].candidates = cands[s];
        out->meta[s].src = src;

        uint32_t *dst = sym_field_ptr(out, sp->id);
        if (dst && src != SYM_SRC_NONE) *dst = resolved;

        if (src == SYM_SRC_SIG) {
            out->sig_count++;
            if (log_fn) {
                log_fn("[riseaim/sym] %-16s addr=0x%08x src=sig scans=1 candidates=1\n",
                       sp->name, resolved);
            }
        } else if (src == SYM_SRC_TABLE) {
            out->table_count++;
            if (log_fn) {
                log_fn("[riseaim/sym] %-16s addr=0x%08x src=table(%s) scans=1 candidates=%u\n",
                       sp->name, resolved, port_ver ? port_ver : "?", cands[s]);
            }
        } else {
            out->fail_count++;
            if (log_fn) {
                log_fn("[riseaim/sym] FAIL sym=%s scans=1 candidates=%u port=%s\n",
                       sp->name, cands[s], port_ver ? port_ver : "?");
            }
        }
    }

    if (out->fail_count == 0u) {
        if (log_fn) {
            if (!is_known) {
                log_fn("[riseaim] unknown port %s, signature-resolved ok=1 (sig=%u/%u)\n",
                       port_ver ? port_ver : "?", out->sig_count, (unsigned)SYM_G_COUNT);
            } else {
                log_fn("[riseaim] port=%s, signature-resolved ok=1 sig=%u/%u table=%u/%u\n",
                       port_ver ? port_ver : "?", out->sig_count, (unsigned)SYM_G_COUNT,
                       out->table_count, (unsigned)SYM_G_COUNT);
            }
        }
        return 1;
    }

    if (log_fn) {
        log_fn("[riseaim] %s port %s, signature-resolved ok=0 (failed=%u/%u), hooks disabled\n",
               is_known ? "known" : "unknown", port_ver ? port_ver : "?",
               out->fail_count, (unsigned)SYM_G_COUNT);
    }
    return -1;
}

static bool guest_range_readable(uint32_t addr, size_t n) {
    uintptr_t p = G_PTR(addr);
    uintptr_t end = p + n;
    while (p < end) {
        MEMORY_BASIC_INFORMATION m;
        if (!VirtualQuery((const void *)p, &m, sizeof(m))) return false;
        if (m.State != MEM_COMMIT || (m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
        uintptr_t reg_end = (uintptr_t)m.BaseAddress + m.RegionSize;
        if (reg_end <= p) return false;
        p = reg_end;
    }
    return true;
}

int sym_resolve_guest_once(SymLogFn log_fn) {
    LONG st = InterlockedCompareExchange(&g_guest_state, 0, 0);
    if (st != 0) return (int)st;

    AcquireSRWLockExclusive(&g_sym_lock);
    st = InterlockedCompareExchange(&g_guest_state, 0, 0);
    if (st != 0) {
        ReleaseSRWLockExclusive(&g_sym_lock);
        return (int)st;
    }

    if (!guest_range_readable(GUEST_TEXT_BASE, GUEST_TEXT_SIZE) ||
        !guest_range_readable(GUEST_DATA_BASE, GUEST_DATA_SIZE)) {
        ReleaseSRWLockExclusive(&g_sym_lock);
        return 0;
    }
    if (G_RD32(GUEST_TEXT_BASE + 4u) == 0u ||
        G_RD32(GUEST_TEXT_BASE + 8u) != 0x30444F4Du ||
        G_RD32(GUEST_TEXT_BASE + 0x53A6F8u) == 0u) {
        ReleaseSRWLockExclusive(&g_sym_lock);
        return 0;
    }
    /* Wait until loader finishes R_ARM_RELATIVE relocation on main's GOT (.bss targets >= 0x0192F000;
       unrelocated NSO .data holds raw image-relative offsets like 0x0188ca48 < 0x0192F000). */
    if (G_RD32(0x01A38BB4u) < 0x0192F000u ||
        G_RD32(0x01A38D80u) < 0x0192F000u ||
        G_RD32(0x01A38D88u) < 0x0192F000u) {
        ReleaseSRWLockExclusive(&g_sym_lock);
        return 0;
    }

    RiseAimGuestSyms tmp = g_riseaim_syms;
    int rc = sym_scan_guest_buffers(
        (const uint8_t *)G_PTR(GUEST_TEXT_BASE), GUEST_TEXT_BASE, GUEST_TEXT_SIZE,
        (const uint8_t *)G_PTR(GUEST_DATA_BASE), GUEST_DATA_BASE, GUEST_DATA_SIZE,
        g_effective_port, g_port_known, &tmp, log_fn);
    if (rc > 0) {
        g_riseaim_syms = tmp;
        InterlockedExchange(&g_guest_state, 1);
    } else {
        InterlockedExchange(&g_guest_state, -1);
    }
    ReleaseSRWLockExclusive(&g_sym_lock);
    return rc;
}

/* ---- Host PE section helper ---- */

static bool get_pe_text_range(HMODULE exe, const unsigned char **out_start, size_t *out_size) {
    if (!exe || !out_start || !out_size) return false;
    const unsigned char *base = (const unsigned char *)exe;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        if (memcmp(sec[i].Name, ".text", 5) == 0 ||
            (sec[i].Characteristics & IMAGE_SCN_CNT_CODE)) {
            *out_start = base + sec[i].VirtualAddress;
            *out_size = sec[i].Misc.VirtualSize ? sec[i].Misc.VirtualSize : sec[i].SizeOfRawData;
            return true;
        }
    }
    return false;
}

/* ---- Host mousecam signature binder + PE table fallback ---- */

typedef struct MousecamBuildEntry {
    uint32_t timestamp;
    uint32_t image_size;
    const char *label;
    uint32_t lock_rva;
    uint32_t dx_rva;
    uint32_t dy_rva;
    uint32_t cam_rva;
    uint32_t stick_runs_rva;
    uint32_t trail_dx_rva;
    uint32_t aimcam_runs_rva;
    uint32_t take_turn_rva;
    uint32_t pitch_turn_rva;
} MousecamBuildEntry;

static const MousecamBuildEntry k_mousecam_builds[] = {
    {
        0x6B07468Du, 0x02A28000u, "0.20.3",
        0x0095E8C8u, 0x00DBA490u, 0x00DBA494u, 0x00DBA498u,
        0x00DBA4A8u, 0x00DBA4B8u, 0x00DBA4A4u, 0x000F05D0u, 0x000F0850u
    },
    {
        0x6B0F07B6u, 0x02A44000u, "0.21.1",
        0x00914920u, 0x00D72280u, 0x00D72284u, 0x00D72288u,
        0x00D72298u, 0x00D722A8u, 0x00D72294u, 0x000F6110u, 0x000F6390u
    },
};

static const unsigned char *find_unique_bytes(const unsigned char *hay, size_t hlen,
                                       const unsigned char *needle, size_t nlen) {
    if (!hay || !needle || !nlen || hlen < nlen) return NULL;
    const unsigned char *found = NULL;
    for (size_t i = 0; i + nlen <= hlen; i++) {
        if (hay[i] == needle[0] && memcmp(hay + i, needle, nlen) == 0) {
            if (found) return NULL;
            found = hay + i;
        }
    }
    return found;
}

static bool host_data_word(HMODULE exe, const volatile void *p) {
    MEMORY_BASIC_INFORMATION m;
    if (!p || ((uintptr_t)p & 3u) || !VirtualQuery((const void *)p, &m, sizeof m)) return false;
    return m.AllocationBase == exe && m.State == MEM_COMMIT && m.Type == MEM_IMAGE &&
           !(m.Protect & PAGE_GUARD) && (m.Protect & (PAGE_READWRITE | PAGE_WRITECOPY)) != 0;
}

bool sym_bind_mousecam(HMODULE exe, SymLogFn log_fn) {
    if (g_riseaim_mousecam.bound) return true;
    if (!exe) return false;

    const unsigned char *base = (const unsigned char *)exe;
    const unsigned char *text_start = NULL;
    size_t text_size = 0;
    if (!get_pe_text_range(exe, &text_start, &text_size)) return false;
    const unsigned char *text_end = text_start + text_size;

    const unsigned char *fn_add = (const unsigned char *)GetProcAddress(exe, "mousecam_add");
    const unsigned char *fn_stat = (const unsigned char *)GetProcAddress(exe, "mousecam_status");
    const unsigned char *fn_init = (const unsigned char *)GetProcAddress(exe, "mousecam_init");
    const unsigned char *fn_smooth = (const unsigned char *)GetProcAddress(exe, "config_live_mouse_smoothing");
    const unsigned char *fn_hler = (const unsigned char *)GetProcAddress(exe, "hle_register");

    RiseAimMousecamBind b;
    memset(&b, 0, sizeof(b));
    bool used_sig = false;

    /* 1. Signature-extract g_lock, g_dx, g_dy from exported mousecam_add */
    if (fn_add && fn_add >= text_start && fn_add + 96 <= text_end) {
        int addss_n = 0;
        for (size_t i = 0; i + 8 <= 96; i++) {
            if (!b.lock_ptr && fn_add[i] == 0x48 && fn_add[i + 1] == 0x8D && (fn_add[i + 2] & 0xC7) == 0x05) {
                int32_t disp = 0;
                memcpy(&disp, fn_add + i + 3, 4);
                b.lock_ptr = (void *)(fn_add + i + 7 + disp);
                i += 6;
                continue;
            }
            if (fn_add[i] == 0xF3 && fn_add[i + 1] == 0x0F && fn_add[i + 2] == 0x58 && (fn_add[i + 3] & 0xC7) == 0x05) {
                int32_t disp = 0;
                memcpy(&disp, fn_add + i + 4, 4);
                volatile float *p = (volatile float *)(void *)(fn_add + i + 8 + disp);
                if (addss_n == 0) b.raw_x = p;
                else if (addss_n == 1) b.raw_y = p;
                addss_n++;
                i += 7;
            }
        }
    }

    /* 2. Signature-extract g_cam from exported mousecam_status */
    if (fn_stat && fn_stat >= text_start && fn_stat + 64 <= text_end) {
        for (size_t i = 0; i + 6 <= 48; i++) {
            if (fn_stat[i] == 0x8B && (fn_stat[i + 1] & 0xC7) == 0x05) {
                int32_t disp = 0;
                memcpy(&disp, fn_stat + i + 2, 4);
                b.cam_ptr = (volatile uint32_t *)(void *)(fn_stat + i + 6 + disp);
                break;
            }
        }
    }

    /* 3. Signature-extract take_turn, aim_pitch_turn, g_trail_dx near mousecam_add */
    if (fn_add && fn_add >= text_start && fn_add + 0x1000 <= text_end) {
        static const unsigned char k_tt_head[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57};
        static const unsigned char k_pt_head[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x30};
        const unsigned char *tt = find_unique_bytes(fn_add, 0x0E00, k_tt_head, sizeof(k_tt_head));
        const unsigned char *pt = find_unique_bytes(fn_add, 0x1000, k_pt_head, sizeof(k_pt_head));
        if (tt) {
            b.take_turn = (SymHostTakeTurn)(void *)tt;
            if (fn_smooth && tt + 0x240 <= text_end) {
                bool saw_smooth = false;
                for (size_t i = 0; i + 8 <= 0x240; i++) {
                    if (!saw_smooth && tt[i] == 0xE8) {
                        int32_t rel = 0;
                        memcpy(&rel, tt + i + 1, 4);
                        if (tt + i + 5 + rel == fn_smooth) {
                            saw_smooth = true;
                            i += 4;
                        }
                    } else if (saw_smooth && tt[i] == 0xF3 && tt[i + 1] == 0x0F && tt[i + 2] == 0x58 && (tt[i + 3] & 0xC7) == 0x05) {
                        int32_t disp = 0;
                        memcpy(&disp, tt + i + 4, 4);
                        b.trail_x = (volatile float *)(void *)(tt + i + 8 + disp);
                        break;
                    }
                }
            }
        }
        if (pt) b.aim_pitch_turn = (SymHostAimPitchTurn)(void *)pt;
    }

    /* Follow AIM_CAMERA's own registration. The second handler is AIM_TURN,
       whose private last_runs is NOT the counter used by camera_stick. */
    if (fn_init && fn_hler && fn_init >= text_start && fn_init + 160 <= text_end) {
        for (size_t i = 0; i + 17 <= 160; ++i) {
            const unsigned char *site = fn_init + i;
            if (site[0] != 0x48 || site[1] != 0x8d || site[2] != 0x15 ||
                site[7] != 0xe8 || site[12] != 0xb9) continue;
            int32_t handler_disp, call_disp;
            uint32_t guest;
            memcpy(&handler_disp, site + 3, 4);
            memcpy(&call_disp, site + 8, 4);
            memcpy(&guest, site + 13, 4);
            if (site + 12 + call_disp != fn_hler ||
                guest != k_guest_sigs[SYM_G_AIM_CAMERA].table_addr_0211) continue;
            const unsigned char *ac = site + 7 + handler_disp;
            if (ac < text_start || ac + 48 > text_end) continue;
            for (size_t j = 0; j + 12 <= 48; ++j) {
                /* g_aimcam_runs = g_stick_runs via a single register.
                   The two counters may be adjacent in either order. */
                if (ac[j] != 0x8b || (ac[j + 1] & 0xc7) != 5 ||
                    ac[j + 6] != 0x89 || ac[j + 7] != ac[j + 1]) continue;
                int32_t src_disp, dst_disp;
                memcpy(&src_disp, ac + j + 2, 4);
                memcpy(&dst_disp, ac + j + 8, 4);
                uintptr_t src = (uintptr_t)(ac + j + 6 + src_disp);
                uintptr_t dst = (uintptr_t)(ac + j + 12 + dst_disp);
                uintptr_t raw = (uintptr_t)b.raw_x;
                if (raw && src >= raw + 12 && src < raw + 0x40 &&
                    dst >= raw + 12 && dst < raw + 0x40 && (src + 4 == dst || dst + 4 == src)) {
                    b.stick_runs = (volatile uint32_t *)src;
                    b.aimcam_runs = (volatile uint32_t *)dst;
                    break;
                }
            }
            break;
        }
    }

    if (b.raw_x && b.raw_y && b.cam_ptr && b.take_turn) {
        used_sig = true;
        b.src = "sig";
    }

    /* 5. Fill any missing piece from verified PE build table (0.20.3 / 0.21.1) */
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    const MousecamBuildEntry *match = NULL;
    for (size_t i = 0; i < sizeof(k_mousecam_builds) / sizeof(k_mousecam_builds[0]); i++) {
        if (nt->FileHeader.TimeDateStamp == k_mousecam_builds[i].timestamp &&
            nt->OptionalHeader.SizeOfImage == k_mousecam_builds[i].image_size) {
            match = &k_mousecam_builds[i];
            break;
        }
    }
    if (match) {
        if (!b.lock_ptr)       b.lock_ptr       = (void *)(base + match->lock_rva);
        if (!b.raw_x)          b.raw_x          = (volatile float *)(void *)(base + match->dx_rva);
        if (!b.raw_y)          b.raw_y          = (volatile float *)(void *)(base + match->dy_rva);
        if (!b.cam_ptr)        b.cam_ptr        = (volatile uint32_t *)(void *)(base + match->cam_rva);
        if (!b.stick_runs)     b.stick_runs     = (volatile uint32_t *)(void *)(base + match->stick_runs_rva);
        if (!b.trail_x)        b.trail_x        = (volatile float *)(void *)(base + match->trail_dx_rva);
        if (!b.aimcam_runs)    b.aimcam_runs    = (volatile uint32_t *)(void *)(base + match->aimcam_runs_rva);
        if (!b.take_turn)      b.take_turn      = (SymHostTakeTurn)(void *)(base + match->take_turn_rva);
        if (!b.aim_pitch_turn) b.aim_pitch_turn = (SymHostAimPitchTurn)(void *)(base + match->pitch_turn_rva);
        if (!used_sig) b.src = match->label;
    }

    if (!host_data_word(exe, b.stick_runs) || !host_data_word(exe, b.aimcam_runs))
        b.stick_runs = b.aimcam_runs = NULL;
    if (!host_data_word(exe, b.cam_ptr)) b.cam_ptr = NULL;
    if (!host_data_word(exe, b.trail_x)) b.trail_x = NULL;
    if (!host_data_word(exe, b.raw_x) || !host_data_word(exe, b.raw_y) || b.raw_x == b.raw_y)
        b.raw_x = b.raw_y = NULL;
    if (!b.stick_runs || !b.cam_ptr || !b.take_turn || !b.aim_pitch_turn || !b.trail_x) {
        if (!g_port_known) {
            if (log_fn) log_fn("[riseaim/sym] incomplete camera layout, skipping mouse queue access\n");
            return false;
        }
        b.src = "sig_partial";
    }
    if (b.raw_x && b.raw_y) {
        b.bound = true;
        if (!b.src) b.src = "sig_partial";
        g_riseaim_mousecam = b;
        if (log_fn) {
            log_fn("[riseaim/sym] mousecam bind ok=1 src=%s dx=%p cam=%p stick_runs=%p aimcam_runs=%p take_turn=%p pitch_turn=%p\n",
                   b.src, (const void *)b.raw_x, (const void *)b.cam_ptr,
                   (const void *)b.stick_runs, (const void *)b.aimcam_runs,
                   (const void *)b.take_turn, (const void *)b.aim_pitch_turn);
        }
        return true;
    }

    if (log_fn) {
        log_fn("[riseaim/sym] FAIL sym=host:mousecam_queue scans=1 candidates=0 ts=0x%08x size=0x%x\n",
               (unsigned)nt->FileHeader.TimeDateStamp, (unsigned)nt->OptionalHeader.SizeOfImage);
    }
    return false;
}

bool sym_mousecam_fallback_take_turn(uint32_t inv, int32_t *dyaw, int32_t *dpitch) {
    if (!g_riseaim_mousecam.bound || !g_riseaim_mousecam.raw_x || !g_riseaim_mousecam.raw_y || !dyaw || !dpitch) {
        return false;
    }
    static float rest_yaw, rest_pitch;
    typedef float (*fn_fvoid)(void);
    typedef bool (*fn_bvoid)(void);
    HMODULE exe = GetModuleHandleA(NULL);
    fn_fvoid p_sens  = (fn_fvoid)GetProcAddress(exe, "config_live_mouse_sensitivity");
    fn_fvoid p_sensy = (fn_fvoid)GetProcAddress(exe, "config_live_mouse_sensitivity_y");
    fn_bvoid p_invy  = (fn_bvoid)GetProcAddress(exe, "config_live_mouse_invert_y");
    float dx = *g_riseaim_mousecam.raw_x;
    float dy = *g_riseaim_mousecam.raw_y;
    *g_riseaim_mousecam.raw_x = 0.0f;
    *g_riseaim_mousecam.raw_y = 0.0f;
    if (dx == 0.0f && dy == 0.0f) return false;
    float sens = p_sens ? p_sens() : 1.0f;
    float sensy = p_sensy ? p_sensy() : 1.0f;
    float scale = 0.08f * (65536.0f / 360.0f) * sens;
    float yaw = -dx * scale;
    float pit = -dy * scale * sensy;
    if (p_invy && p_invy()) pit = -pit;
    if (inv & 1u) pit = -pit;
    if (inv & 2u) yaw = -yaw;
    yaw += rest_yaw;
    pit += rest_pitch;
    *dyaw = (int32_t)yaw;
    *dpitch = (int32_t)pit;
    rest_yaw = yaw - (float)*dyaw;
    rest_pitch = pit - (float)*dpitch;
    return true;
}

/* ---- Host cimgui resolution via PE exports OR hle_lookup_impl thunks ---- */

static int collect_aligned_calls(const unsigned char *fn,
                                 const unsigned char *text_start, size_t text_size,
                                 size_t max_bytes, const unsigned char *stop_target,
                                 const unsigned char **out_targets, int max_targets) {
    if (!fn || !text_start || !text_size || !out_targets || max_targets <= 0) return 0;
    const unsigned char *text_end = text_start + text_size;
    if (fn < text_start || fn >= text_end) return 0;
    size_t avail = (size_t)(text_end - fn);
    if (avail > max_bytes) avail = max_bytes;
    int n = 0;
    for (size_t i = 0; i + 5 <= avail; i++) {
        if (i > 16 && fn[i] == 0xCC && fn[i + 1] == 0xCC) break;
        if (fn[i] == 0xE8 || fn[i] == 0xE9) {
            int32_t disp = 0;
            memcpy(&disp, fn + i + 1, 4);
            const unsigned char *tgt = fn + i + 5 + disp;
            if (tgt >= text_start && tgt < text_end && (((uintptr_t)(tgt - text_start)) & 15u) == 0u) {
                if (stop_target && tgt == stop_target) break;
                if (n < max_targets) out_targets[n++] = tgt;
            }
        }
    }
    return n;
}

int sym_extract_cimgui_from_thunks(const unsigned char *text_base, size_t text_size,
                                   const unsigned char *const *thunks, int count,
                                   int end_index, void **out_ptrs) {
    if (!text_base || !text_size || !thunks || count <= 0 || count > 64 ||
        end_index < 0 || end_index >= count || !out_ptrs) {
        return 0;
    }
    memset(out_ptrs, 0, (size_t)count * sizeof(void *));

    const unsigned char *end_calls[16];
    int ne = collect_aligned_calls(thunks[end_index], text_base, text_size, 160, NULL, end_calls, 16);
    if (ne < 3) return 0;
    const unsigned char *ig_enter = end_calls[0];
    const unsigned char *ig_leave = end_calls[2];

    const unsigned char *per_sym[64][16];
    int per_cnt[64];
    const unsigned char *uniq_targets[256];
    int uniq_freq[256];
    int nuniq = 0;

    for (int i = 0; i < count; i++) {
        per_cnt[i] = 0;
        if (!thunks[i]) continue;
        const unsigned char *raw_calls[16];
        int nr = collect_aligned_calls(thunks[i], text_base, text_size, 320, ig_leave, raw_calls, 16);
        bool saw_enter = false;
        const unsigned char *seen_in_sym[16];
        int nseen = 0;
        for (int j = 0; j < nr; j++) {
            if (raw_calls[j] == ig_enter) {
                saw_enter = true;
                continue;
            }
            if (!saw_enter) continue;
            if (per_cnt[i] < 16) per_sym[i][per_cnt[i]++] = raw_calls[j];
            bool dup = false;
            for (int k = 0; k < nseen; k++) {
                if (seen_in_sym[k] == raw_calls[j]) { dup = true; break; }
            }
            if (!dup && nseen < 16) {
                seen_in_sym[nseen++] = raw_calls[j];
                int idx = -1;
                for (int u = 0; u < nuniq; u++) {
                    if (uniq_targets[u] == raw_calls[j]) { idx = u; break; }
                }
                if (idx >= 0) uniq_freq[idx]++;
                else if (nuniq < 256) {
                    uniq_targets[nuniq] = raw_calls[j];
                    uniq_freq[nuniq] = 1;
                    nuniq++;
                }
            }
        }
    }

    int resolved = 0;
    const unsigned char *min_ig = NULL, *max_ig = NULL;
    for (int i = 0; i < count; i++) {
        const unsigned char *cand = NULL;
        int nc = 0;
        for (int j = 0; j < per_cnt[i]; j++) {
            const unsigned char *t = per_sym[i][j];
            int freq = 1;
            for (int u = 0; u < nuniq; u++) {
                if (uniq_targets[u] == t) { freq = uniq_freq[u]; break; }
            }
            if (freq >= 2) continue; /* shared Forge helper (m_in/m_out/m_after/forge_format) */
            if (t != cand) {
                cand = t;
                nc++;
            }
        }
        if (nc == 1 && cand) {
            out_ptrs[i] = (void *)cand;
            resolved++;
            if (!min_ig || cand < min_ig) min_ig = cand;
            if (!max_ig || cand > max_ig) max_ig = cand;
        }
    }

    /* Pass 2: if a thunk calls a single-use Forge helper (e.g., ig_numfmt in 0.23.4's
     * ig_igSliderFloat) alongside the wrapped cimgui target, pick the unique candidate
     * residing within the contiguous cimgui code span established in Pass 1. */
    if (resolved >= 8 && min_ig && max_ig) {
        const size_t margin = 0x40000u;
        const unsigned char *span_lo = (min_ig > text_base + margin) ? (min_ig - margin) : text_base;
        const unsigned char *span_hi = (max_ig + margin < text_base + text_size) ? (max_ig + margin) : (text_base + text_size);
        for (int i = 0; i < count; i++) {
            if (out_ptrs[i] || per_cnt[i] <= 0) continue;
            const unsigned char *cand = NULL;
            int nc = 0;
            for (int j = 0; j < per_cnt[i]; j++) {
                const unsigned char *t = per_sym[i][j];
                int freq = 1;
                for (int u = 0; u < nuniq; u++) {
                    if (uniq_targets[u] == t) { freq = uniq_freq[u]; break; }
                }
                if (freq >= 2) continue;
                if (t < span_lo || t > span_hi) continue;
                if (t != cand) {
                    cand = t;
                    nc++;
                }
            }
            if (nc == 1 && cand) {
                out_ptrs[i] = (void *)cand;
                resolved++;
            }
        }
    }
    return resolved;
}

int sym_resolve_cimgui_table(HMODULE exe, const char *const *names, int count,
                             void **out_ptrs, const char **out_src, SymLogFn log_fn) {
    if (!exe || !names || !out_ptrs || count <= 0 || count > 64) return 0;
    memset(out_ptrs, 0, (size_t)count * sizeof(void *));

    /* 1. Try direct PE exports first (0.20.3) */
    int exp_ok = 0;
    for (int i = 0; i < count; i++) {
        out_ptrs[i] = (void *)GetProcAddress(exe, names[i]);
        if (out_ptrs[i]) exp_ok++;
    }
    if (exp_ok == count) {
        if (out_src) *out_src = "export";
        if (log_fn) log_fn("[riseaim/padmenu] cimgui resolved=%d/%d src=export\n", exp_ok, count);
        return exp_ok;
    }

    /* 2. Extract directly from Forge's registered HLE thunks (0.21.1+ where ig* exports were stripped) */
    typedef void *(*fn_hle_lookup_impl)(const char *name);
    fn_hle_lookup_impl p_lookup = (fn_hle_lookup_impl)GetProcAddress(exe, "hle_lookup_impl");
    const unsigned char *text_start = NULL;
    size_t text_size = 0;
    if (!p_lookup || !get_pe_text_range(exe, &text_start, &text_size)) {
        if (out_src) *out_src = "none";
        if (log_fn) {
            log_fn("[riseaim/sym] FAIL sym=cimgui:hle_lookup_impl scans=1 candidates=0\n");
        }
        return exp_ok;
    }

    const unsigned char *thunks[64];
    int end_index = -1;
    for (int i = 0; i < count; i++) {
        thunks[i] = (const unsigned char *)p_lookup(names[i]);
        if (strcmp(names[i], "igEnd") == 0) end_index = i;
    }
    if (end_index < 0 || !thunks[end_index]) {
        if (out_src) *out_src = "none";
        if (log_fn) log_fn("[riseaim/sym] FAIL sym=cimgui:igEnd_thunk scans=1 candidates=0\n");
        return exp_ok;
    }

    void *extracted[64];
    int n_ext = sym_extract_cimgui_from_thunks(text_start, text_size, thunks, count, end_index, extracted);
    int total_ok = 0;
    for (int i = 0; i < count; i++) {
        if (!out_ptrs[i] && extracted[i]) out_ptrs[i] = extracted[i];
        if (out_ptrs[i]) {
            total_ok++;
        } else if (log_fn) {
            log_fn("[riseaim/sym] FAIL sym=cimgui:%s scans=1 candidates=0\n", names[i]);
        }
    }
    if (out_src) *out_src = (n_ext > 0) ? "hle_thunk_sig" : "export_partial";
    if (log_fn) {
        log_fn("[riseaim/padmenu] cimgui resolved=%d/%d src=%s\n",
               total_ok, count, out_src ? *out_src : "hle_thunk_sig");
    }
    return total_ok;
}

/* ---- Host x86-64 prologue instruction length decoder & RIP-relocator ---- */

#if defined(_WIN64)
static void write_abs_jmp(unsigned char *dst, const void *to) {
    dst[0] = 0xFF; dst[1] = 0x25;
    dst[2] = dst[3] = dst[4] = dst[5] = 0x00;
    uint64_t addr = (uint64_t)(uintptr_t)to;
    memcpy(dst + 6, &addr, 8);
}

static int swap16_cas(unsigned char *at, const unsigned char *expect, const unsigned char *repl) {
    unsigned long long lo = 0, hi = 0, nlo = 0, nhi = 0;
    memcpy(&lo, expect, 8);
    memcpy(&hi, expect + 8, 8);
    memcpy(&nlo, repl, 8);
    memcpy(&nhi, repl + 8, 8);
    unsigned char ok;
    __asm__ __volatile__(
        "lock cmpxchg16b %1\n\t"
        "sete %0"
        : "=q"(ok), "+m"(*(volatile unsigned char(*)[16])at), "+a"(lo), "+d"(hi)
        : "b"(nlo), "c"(nhi)
        : "cc", "memory");
    return ok;
}

/* Decode one ModRM + SIB + disp sequence length starting at modrm byte. Returns -1 if unsupported. */
static int modrm_extra_len(const unsigned char *p, bool *out_rip_rel) {
    unsigned char modrm = p[0];
    unsigned char mod = (modrm >> 6) & 3u;
    unsigned char rm = modrm & 7u;
    int len = 1;
    if (out_rip_rel) *out_rip_rel = false;
    if (mod == 3u) return 1;
    if (rm == 4u) len++; /* SIB byte */
    if (mod == 0u) {
        if (rm == 5u) {
            if (out_rip_rel) *out_rip_rel = true;
            return len + 4;
        }
        if (rm == 4u && (p[1] & 7u) == 5u) return len + 4;
        return len;
    }
    if (mod == 1u) return len + 1;
    return len + 4; /* mod == 2 */
}

int sym_build_x64_trampoline(const unsigned char *target, size_t min_bytes,
                             unsigned char *tramp_out, size_t tramp_cap,
                             size_t *out_copied, size_t *out_tramp_len) {
    if (!target || !tramp_out || tramp_cap < 64u || min_bytes < 14u || min_bytes > 24u) return 0;

    size_t src = 0;
    size_t dst = 0;
    /* Reserve tail space for absolute pointer pool if needed (call rel32 -> indirect call) */
    uint64_t call_targets[4];
    size_t call_patch_at[4];
    int ncalls = 0;

    while (src < min_bytes) {
        if (src >= 28u || dst + 24u >= tramp_cap) return 0;
        const unsigned char *p = target + src;
        unsigned char b0 = p[0];

        /* Single-byte push r64 (50..57) or nop (90) */
        if ((b0 >= 0x50u && b0 <= 0x57u) || b0 == 0x90u) {
            tramp_out[dst++] = b0;
            src += 1;
            continue;
        }
        /* REX.B push r8..r15 (41 50..57) */
        if (b0 == 0x41u && p[1] >= 0x50u && p[1] <= 0x57u) {
            tramp_out[dst++] = b0;
            tramp_out[dst++] = p[1];
            src += 2;
            continue;
        }
        /* mov reg32, imm32 (B8..BF imm32) — e.g., mov eax, 0x21c8 before __chkstk */
        if (b0 >= 0xB8u && b0 <= 0xBFu) {
            memcpy(tramp_out + dst, p, 5);
            dst += 5;
            src += 5;
            continue;
        }
        /* call rel32 (E8 disp32) — e.g., call ___chkstk_ms */
        if (b0 == 0xE8u && ncalls < 4) {
            int32_t rel = 0;
            memcpy(&rel, p + 1, 4);
            call_targets[ncalls] = (uint64_t)(uintptr_t)(target + src + 5 + rel);
            /* emit ff 15 <disp32> (call qword ptr [rip + disp32]) */
            tramp_out[dst] = 0xFF;
            tramp_out[dst + 1] = 0x15;
            call_patch_at[ncalls] = dst + 2;
            memset(tramp_out + dst + 2, 0, 4);
            ncalls++;
            dst += 6;
            src += 5;
            continue;
        }
        /* 0F 29 /r (movaps [rsp+...], xmm) or 0F 28 /r (movaps xmm, xmm) */
        if (b0 == 0x0Fu && (p[1] == 0x28u || p[1] == 0x29u || p[1] == 0x10u || p[1] == 0x11u)) {
            bool rip = false;
            int ml = modrm_extra_len(p + 2, &rip);
            if (rip || ml < 1) return 0;
            size_t ilen = 2u + (size_t)ml;
            memcpy(tramp_out + dst, p, ilen);
            dst += ilen;
            src += ilen;
            continue;
        }
        /* REX prefix (40..4F) */
        if (b0 >= 0x40u && b0 <= 0x4Fu) {
            unsigned char op = p[1];
            /* sub/add/cmp r/m, imm8 (83 /r ib) */
            if (op == 0x83u) {
                bool rip = false;
                int ml = modrm_extra_len(p + 2, &rip);
                if (rip || ml < 1) return 0;
                size_t ilen = 2u + (size_t)ml + 1u;
                memcpy(tramp_out + dst, p, ilen);
                dst += ilen;
                src += ilen;
                continue;
            }
            /* sub/add/cmp r/m, imm32 (81 /r id) */
            if (op == 0x81u) {
                bool rip = false;
                int ml = modrm_extra_len(p + 2, &rip);
                if (rip || ml < 1) return 0;
                size_t ilen = 2u + (size_t)ml + 4u;
                memcpy(tramp_out + dst, p, ilen);
                dst += ilen;
                src += ilen;
                continue;
            }
            /* 0F 9x /r (setcc) or 0F 29 /r (REX movaps) */
            if (op == 0x0Fu && ((p[2] >= 0x90u && p[2] <= 0x9Fu) || p[2] == 0x28u || p[2] == 0x29u)) {
                bool rip = false;
                int ml = modrm_extra_len(p + 3, &rip);
                if (rip || ml < 1) return 0;
                size_t ilen = 3u + (size_t)ml;
                memcpy(tramp_out + dst, p, ilen);
                dst += ilen;
                src += ilen;
                continue;
            }
            /* mov/sub/add/xor/test/lea/movsxd (89/8B/29/01/31/85/8D/63) */
            if (op == 0x89u || op == 0x8Bu || op == 0x29u || op == 0x01u ||
                op == 0x31u || op == 0x85u || op == 0x8Du || op == 0x63u) {
                bool rip = false;
                int ml = modrm_extra_len(p + 2, &rip);
                if (ml < 1) return 0;
                size_t ilen = 2u + (size_t)ml;
                if (!rip) {
                    memcpy(tramp_out + dst, p, ilen);
                    dst += ilen;
                    src += ilen;
                    continue;
                }
                /* Relocate RIP-relative load/lea into destination register reg = (REX.R<<3)|((modrm>>3)&7) */
                if ((b0 & 0x08u) && (op == 0x8Bu || op == 0x8Du || op == 0x63u)) {
                    int reg = (int)(((b0 & 0x04u) ? 8 : 0) | ((p[2] >> 3) & 7u));
                    int32_t disp = 0;
                    memcpy(&disp, p + 3, 4);
                    uint64_t abs_addr = (uint64_t)(uintptr_t)(target + src + ilen + disp);
                    /* movabs reg, abs_addr */
                    tramp_out[dst++] = (reg >= 8) ? 0x49u : 0x48u;
                    tramp_out[dst++] = (unsigned char)(0xB8u + (reg & 7));
                    memcpy(tramp_out + dst, &abs_addr, 8);
                    dst += 8;
                    if (op == 0x8Bu || op == 0x63u) {
                        /* mov reg, [reg] (48/4D 8B/63 (reg<<3)|reg) — special-case rbp/r13 (mod=01 disp8=0) */
                        tramp_out[dst++] = (reg >= 8) ? 0x4Du : 0x48u;
                        tramp_out[dst++] = op;
                        int r3 = reg & 7;
                        if (r3 == 5) {
                            tramp_out[dst++] = (unsigned char)(0x40u | (r3 << 3) | r3);
                            tramp_out[dst++] = 0x00u;
                        } else if (r3 == 4) {
                            tramp_out[dst++] = (unsigned char)((r3 << 3) | 4u);
                            tramp_out[dst++] = 0x24u;
                        } else {
                            tramp_out[dst++] = (unsigned char)((r3 << 3) | r3);
                        }
                    }
                    src += ilen;
                    continue;
                }
                return 0;
            }
        }
        /* Non-REX 32-bit mov/test/xor/sub (89/8B/85/31/29) */
        if (b0 == 0x89u || b0 == 0x8Bu || b0 == 0x85u || b0 == 0x31u || b0 == 0x29u) {
            bool rip = false;
            int ml = modrm_extra_len(p + 1, &rip);
            if (rip || ml < 1) return 0;
            size_t ilen = 1u + (size_t)ml;
            memcpy(tramp_out + dst, p, ilen);
            dst += ilen;
            src += ilen;
            continue;
        }
        return 0;
    }

    /* Emit final jump back to target + src */
    if (dst + 14u + (size_t)ncalls * 8u + 8u > tramp_cap) return 0;
    write_abs_jmp(tramp_out + dst, target + src);
    dst += 14u;
    /* Align literal pool for indirect call targets */
    while (dst & 7u) tramp_out[dst++] = 0x90u;
    for (int k = 0; k < ncalls; k++) {
        size_t slot = dst;
        memcpy(tramp_out + slot, &call_targets[k], 8);
        dst += 8;
        int32_t rel = (int32_t)((intptr_t)slot - (intptr_t)(call_patch_at[k] + 4u));
        memcpy(tramp_out + call_patch_at[k], &rel, 4);
    }

    if (out_copied) *out_copied = src;
    if (out_tramp_len) *out_tramp_len = dst;
    return 1;
}

bool sym_install_x64_detour(const char *name, unsigned char *target, const void *hook_fn,
                            size_t min_bytes, SymX64Detour *detour, SymLogFn log_fn) {
    if (!target || !hook_fn || !detour) return false;
    if (InterlockedCompareExchange(&detour->installed, 0, 0)) return true;

    unsigned char tramp_buf[96];
    size_t copied = 0, tramp_len = 0;
    if (!sym_build_x64_trampoline(target, min_bytes, tramp_buf, sizeof(tramp_buf), &copied, &tramp_len) ||
        copied > sizeof(detour->saved)) {
        if (log_fn) {
            log_fn("[riseaim/sym] FAIL host_detour=%s target=%p head=%02x%02x%02x%02x%02x%02x%02x%02x\n",
                   name ? name : "?", (void *)target,
                   target[0], target[1], target[2], target[3],
                   target[4], target[5], target[6], target[7]);
        }
        return false;
    }

    unsigned char *tramp = (unsigned char *)VirtualAlloc(
        NULL, 128, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return false;
    memcpy(tramp, tramp_buf, tramp_len);
    FlushInstructionCache(GetCurrentProcess(), tramp, tramp_len);

    unsigned char patch[32];
    write_abs_jmp(patch, hook_fn);
    for (size_t i = 14; i < copied; i++) patch[i] = 0x90u;

    DWORD old = 0, ignore = 0;
    if (!VirtualProtect(target, copied, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return false;
    }
    memcpy(detour->saved, target, copied);
    detour->target = target;
    detour->trampoline = (void *)tramp;
    detour->patch_len = copied;

    bool ok = true;
    if ((((uintptr_t)target) & 15u) == 0u && copied == 16u) {
        ok = swap16_cas(target, detour->saved, patch) != 0;
    } else {
        memcpy(target, patch, copied);
    }
    VirtualProtect(target, copied, old, &ignore);
    if (!ok) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        detour->target = NULL;
        detour->trampoline = NULL;
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), target, copied);
    InterlockedExchange(&detour->installed, 1);
    if (log_fn) {
        log_fn("[riseaim/sym] host_detour=%s target=%p copied=%u trampoline=%p ok=1\n",
               name ? name : "?", (void *)target, (unsigned)copied, (void *)tramp);
    }
    return true;
}

void sym_remove_x64_detour(SymX64Detour *detour, SymLogFn log_fn) {
    (void)log_fn;
    if (!detour || !InterlockedCompareExchange(&detour->installed, 0, 0) || !detour->target) return;
    DWORD old = 0, ignore = 0;
    if (VirtualProtect(detour->target, detour->patch_len, PAGE_EXECUTE_READWRITE, &old)) {
        if ((((uintptr_t)detour->target) & 15u) == 0u && detour->patch_len == 16u) {
            unsigned char cur[16];
            memcpy(cur, detour->target, 16);
            swap16_cas(detour->target, cur, detour->saved);
        } else {
            memcpy(detour->target, detour->saved, detour->patch_len);
        }
        VirtualProtect(detour->target, detour->patch_len, old, &ignore);
        FlushInstructionCache(GetCurrentProcess(), detour->target, detour->patch_len);
    }
    InterlockedExchange(&detour->installed, 0);
}
#else
int sym_build_x64_trampoline(const unsigned char *target, size_t min_bytes,
                             unsigned char *tramp_out, size_t tramp_cap,
                             size_t *out_copied, size_t *out_tramp_len) {
    (void)target; (void)min_bytes; (void)tramp_out; (void)tramp_cap; (void)out_copied; (void)out_tramp_len;
    return 0;
}
bool sym_install_x64_detour(const char *name, unsigned char *target, const void *hook_fn,
                            size_t min_bytes, SymX64Detour *detour, SymLogFn log_fn) {
    (void)name; (void)target; (void)hook_fn; (void)min_bytes; (void)detour; (void)log_fn;
    return false;
}
void sym_remove_x64_detour(SymX64Detour *detour, SymLogFn log_fn) {
    (void)detour; (void)log_fn;
}
#endif
