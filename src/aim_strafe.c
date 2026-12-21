// MHGURecomp (Windows x64), HBG aimed walk. Guest angles are one turn per 65536.
#include <windows.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine_module_api.h"
#include "keymap.h"
#include "pad_config.h"
#include "sym_resolve.h"

#define STICK_HEADING    (g_riseaim_syms.stick_heading)
#define AIM_TURN         (g_riseaim_syms.aim_turn)
#define CAMERA_STICK     (g_riseaim_syms.camera_stick)
#define SET_ACTION       (g_riseaim_syms.set_action)
#define SET_ACTION_VT    (g_riseaim_syms.set_action_vt)
#define ROOT_MOTION      (g_riseaim_syms.root_motion)
#define ANIM_MOTION      (g_riseaim_syms.anim_motion)
#define BODY_YAW         0xfecu
#define AIM_YAW          0x14a0u
#define BODY_TURN        (g_riseaim_syms.body_turn)
#define BODY_STORE       0x480898u
#define AIM_CAMERA       (g_riseaim_syms.aim_camera)
#define HBG_RETICLE_MODE (g_riseaim_syms.hbg_reticle_mode)
#define HBG_MUZZLE_POS   (g_riseaim_syms.hbg_muzzle_pos)
#define HBG_AIM_ACT      (g_riseaim_syms.hbg_aim_act)
#define GUEST(a) ((uintptr_t)(0x10000000000ull + (uint32_t)(a)))
#define U8(a)  (*(volatile uint8_t *)GUEST(a))
#define U16(a) (*(volatile uint16_t *)GUEST(a))
#define U32(a) (*(volatile uint32_t *)GUEST(a))
#define F32(a) (*(volatile float *)GUEST(a))

typedef struct __attribute__((aligned(16))) {
    uint32_t r[16];
    uint32_t pc;
    uint32_t nf, zf, cf, vf;
    uint32_t qf, ge, fpscr, tpidruro, tpidrurw, excl_addr, _pad0;
    uint64_t excl_val;
    void *thread;
    uint8_t _pad[256 - 128];
    union {
        uint64_t d[32];
        uint32_t s[64];
        float f[64];
    } v;
} Cpu;
_Static_assert(offsetof(Cpu, v) == 256, "Cpu.v offset");
typedef void (*Hook)(Cpu *);
static void *(*lookup)(uint32_t);
static uint32_t (*register_hook)(const char *, Hook);
static bool (*set_outer)(uint32_t, uint32_t);
static void (*next_hook)(Cpu *, uint32_t);
static int (*weapon)(void);
static const char *(*view_context)(void);
static void (*input_get)(uint64_t *, int32_t *);
static volatile uint64_t *present;
static const MhguHost *host;
extern volatile LONG riseaim_jump_enabled;
extern void riseaim_jump_sample(uint32_t p, uint32_t cam);
extern volatile LONG riseaim_session_enabled;
extern void riseaim_session_sample(uint32_t p, uint32_t cam);
extern void riseaim_session_note_snap(uint64_t frame, uint8_t state);
extern void riseaim_session_add_mouse_dx(uint64_t frame, float dx);
static HANDLE loader, stop_event;
static LONG ready;
static int snap_cap;
static int crouch_no_wasd_cam = 1;
static uint32_t snap_pc;
static uint32_t last_cam;
static uint64_t last_stick_present;
static struct {
    uint32_t player;
    bool down, guest_aim, pending, wrote;
    uint64_t last_write, last_log, last_ambiguous;
} snap;

static bool holding_aim(uint32_t p);
static bool is_roll(uint32_t p);

/* The player, camera, and nearby actors are checked repeatedly by nested
 * callbacks. Reuse successful committed-region checks for this game thread.
 * Real MHGURecomp reserves the 4 GB guest window with MEM_WRITE_WATCH and
 * commits pages lazily without decommitting active heap; every VirtualQuery on
 * that VAD walks PTEs and contends with the renderer's GetWriteWatch lock.
 * Refreshing verified committed ranges every 500 ms cuts kernel VirtualQuery
 * calls from hundreds/thousands per second down to ~2/s while never caching
 * player flags/angles or failed checks. Unit tests keep TTL=0 to assert
 * immediate per-frame VirtualProtect expiry. */
#define CHECKED_RANGES_MAX 8u
typedef struct { uintptr_t start, end; uint64_t expire_ms; } CheckedRange;
static _Thread_local struct {
    uint64_t frame;
    CheckedRange ranges[CHECKED_RANGES_MAX];
    unsigned next;
} checked;
#ifdef AIM_STRAFE_TEST
static uint64_t guest_cache_ttl_ms = 0;
#else
static uint64_t guest_cache_ttl_ms = 500ull;
#endif
static int camera_diagnostics;

/* First observations only, reset on DLL load. No per-frame files, input history
   or per-player data; these bits distinguish "installed" from "actually ran". */
enum { SEEN_AIM = 1, SEEN_WALK = 2, SEEN_LATERAL = 4, SEEN_ROOT = 8, SEEN_ROTATION = 16 };
static volatile LONG observations;
static void observe(LONG bit) {
    if (!(observations & bit)) InterlockedOr(&observations, bit);
}
void aim_strafe_write_diag(FILE *f) {
    LONG seen = InterlockedCompareExchange(&observations, 0, 0);
    fprintf(f, "aim_seen=%d walk_seen=%d lateral_basis_seen=%d root_basis_seen=%d animation_rotated=%d\n",
            !!(seen & SEEN_AIM), !!(seen & SEEN_WALK), !!(seen & SEEN_LATERAL),
            !!(seen & SEEN_ROOT), !!(seen & SEEN_ROTATION));
}

static bool guest_readable(uint32_t a, size_t n) {
    if (!n || n > UINT32_MAX - a) return false;
    uintptr_t begin = GUEST(a), end = begin + n;
    uint64_t frame = present ? *present : 0;
    uint64_t ttl = guest_cache_ttl_ms;
    uint64_t now = ttl ? GetTickCount64() : 0;
    if (ttl) {
        for (unsigned i = 0; i < CHECKED_RANGES_MAX; ++i) {
            CheckedRange r = checked.ranges[i];
            if (r.start <= begin && end <= r.end && now < r.expire_ms) return true;
        }
    } else if (frame && checked.frame == frame) {
        for (unsigned i = 0; i < CHECKED_RANGES_MAX; ++i) {
            CheckedRange r = checked.ranges[i];
            if (r.start <= begin && end <= r.end) return true;
        }
    } else {
        checked.frame = frame;
        memset(checked.ranges, 0, sizeof checked.ranges);
        checked.next = 0;
    }
    MEMORY_BASIC_INFORMATION m;
    if (!VirtualQuery((const void *)begin, &m, sizeof m) || m.State != MEM_COMMIT ||
        (m.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    uintptr_t limit = (uintptr_t)m.BaseAddress + m.RegionSize;
    if (end > limit) return false;
    if (ttl || frame) {
        CheckedRange *slot = &checked.ranges[checked.next++ & (CHECKED_RANGES_MAX - 1u)];
        slot->start = (uintptr_t)m.BaseAddress;
        slot->end = limit;
        slot->expire_ms = ttl ? (now + ttl) : 0;
    }
    return true;
}

static bool valid_player(uint32_t p) {
    return p >= 0x08000000u && p <= 0xf0000000u - 0x2510u && !(p & 3) &&
           guest_readable(p, 0x2510u) && (U8(p + 0x13cc) & 1);
}

static bool strafe_valid_cam_for(uint32_t cam, uint32_t p) {
    return cam >= 0x08000000u && cam <= 0xf0000000u - 0x1000u && !(cam & 3) &&
           guest_readable(cam + 0x85cu, 4) && U32(cam + 0x85cu) == p &&
           guest_readable(cam + 0x9d8u, 24);
}

// Runtime-bound host mousecam queue & helpers (resolved by signature scan first,
// PE build table fallback for 0.20.3 / 0.21.1).
static unsigned char *image;
#define RAW_X       (g_riseaim_mousecam.raw_x ? *g_riseaim_mousecam.raw_x : 0.0f)
#define TRAIL_X     (g_riseaim_mousecam.trail_x ? *g_riseaim_mousecam.trail_x : 0.0f)
static inline void sync_mousecam_runs(void) {
    if (g_riseaim_mousecam.stick_runs && g_riseaim_mousecam.aimcam_runs) {
        *g_riseaim_mousecam.aimcam_runs = *g_riseaim_mousecam.stick_runs;
    }
}

typedef SymHostTakeTurn HostTakeTurn;
typedef SymHostAimPitchTurn HostAimPitchTurn;
static HostTakeTurn host_take_turn;
static HostAimPitchTurn host_aim_pitch_turn;
static uint64_t last_turn_present;

static uint32_t resolve_cam(uint32_t p) {
    if (strafe_valid_cam_for(last_cam, p)) return last_cam;
    if (g_riseaim_mousecam.cam_ptr) {
        uint32_t cand = *g_riseaim_mousecam.cam_ptr;
        if (strafe_valid_cam_for(cand, p)) {
            last_cam = cand;
            return cand;
        }
    }
    return 0;
}

enum SnapGate { GATE_CONTEXT, GATE_PLAYER, GATE_WEAPON, GATE_DRAWN, GATE_MASK, GATE_AIM, GATE_OK };
static void snap_skip(enum SnapGate gate, const char *ctx) {
    if (!camera_diagnostics) return;
    static const char *const reasons[] = {"context", "player", "weapon", "drawn", "state_mask", "holding_aim"};
    static uint64_t last[sizeof reasons / sizeof reasons[0]];
    uint64_t now = GetTickCount64();
    if (!last[gate] || now - last[gate] >= 1000) {
        host->log("[riseaim/aimsnap] skip=%s frame=%llu ctx=%s\n",
                  reasons[gate], (unsigned long long)*present, ctx ? ctx : "unknown");
        last[gate] = now;
    }
}

static void snap_at(uint32_t p, volatile uint32_t *destination) {
    const char *ctx = view_context ? view_context() : NULL;
    bool down = keymap_is_down(KM_WEAPON_R) != 0;
    if (!ctx || strcmp(ctx, "FIELD") != 0) {
        bool pressed = down && !snap.down;
        snap.pending = false;
        snap.down = down;
        snap.guest_aim = false;
        if (pressed) {
            snap_skip(GATE_CONTEXT, ctx);
            if (riseaim_session_enabled) riseaim_session_note_snap(*present, 2);
        }
        return;
    }
    if (p < 0x08000000u || p > 0xf0000000u - 0x2510u || (p & 3) || !guest_readable(p, 0x2510u)) {
        if (p == snap.player) snap.pending = false;
        snap_skip(GATE_PLAYER, ctx);
        if (riseaim_session_enabled) riseaim_session_note_snap(*present, 2);
        return;
    }
    if (!(U8(p + 0x13cc) & 1)) {
        if (p == snap.player) snap.pending = false;
        return;
    }
    if (!InterlockedCompareExchange(&ready, 0, 0)) {
        snap.pending = false;
        return;
    }
    bool guest_aim = (U32(p + 0x13f4) & 0x8000) != 0;
    bool new_player = (p != snap.player);
    if (new_player) {
        snap.player = p;
        snap.pending = false;
        snap.down = down;
        snap.guest_aim = guest_aim;
        return;
    }
    bool phys_pressed = down && !snap.down;
    bool guest_pressed = guest_aim && !snap.guest_aim;
    bool pressed = phys_pressed || guest_pressed;
    snap.down = down;
    snap.guest_aim = guest_aim;
    enum SnapGate reason;
    if (weapon() != 4) reason = GATE_WEAPON;
    else if (!U8(p + 0x114c)) reason = GATE_DRAWN;
    else if ((U32(p + 0x4bc) & 0x2020) || is_roll(p)) reason = GATE_MASK;
    else reason = GATE_OK;
    if (reason != GATE_OK) {
        bool was_armed = pressed || snap.pending;
        snap.pending = false;
        if (was_armed) {
            snap_skip(reason, ctx);
            if (riseaim_session_enabled) riseaim_session_note_snap(*present, 2);
        }
        return;
    }
    if (!down && !guest_aim) snap.pending = false;
    if (pressed) snap.pending = true; // physical or guest aim rising edge
    if ((!down && !guest_aim) || !holding_aim(p)) {
        if (phys_pressed) {
            snap_skip(GATE_AIM, ctx);
            if (riseaim_session_enabled) riseaim_session_note_snap(*present, 2);
        }
        return;
    }
    if (snap_cap <= 0) {
        snap.pending = false;
        return;
    }
    uint64_t frame = *present;
    if (!snap.pending || (snap.wrote && snap.last_write == frame)) return;

    uint32_t cam = (destination == &U32(p + BODY_YAW)) ? resolve_cam(p) : 0;
    uint16_t target = cam ? (uint16_t)(U16(cam + 0x9dcu) ^ 0x8000u) : U16(p + AIM_YAW);
    if (cam) {
        uint16_t cam_back = (uint16_t)(target ^ 0x8000u);
        U32(p + AIM_YAW) = target;
        U32(cam + 0x9e4) = cam_back;
        U32(cam + 0x9ec) = cam_back;
        U32(cam + 0x9dc) = cam_back;
    }

    uint16_t body = U16(p + BODY_YAW);
    int diff = (int16_t)(target - body);
    if (diff == INT16_MIN && snap_cap < 32760) {
        snap.pending = false;
        uint64_t now = GetTickCount64();
        if (camera_diagnostics && (!snap.last_ambiguous || now - snap.last_ambiguous >= 1000)) {
            host->log("[riseaim/aimsnap] skip=180deg_ambiguous frame=%llu ctx=%s\n",
                      (unsigned long long)frame, ctx);
            snap.last_ambiguous = now;
        }
        if (riseaim_session_enabled) riseaim_session_note_snap(frame, 2);
        return;
    }
    if (abs(diff) <= 32) {
        snap.pending = false;
        if (cam) {
            snap.wrote = true;
            snap.last_write = frame;
        }
        return;
    }
    int step = (snap_cap >= 32760) ? diff : (diff < -snap_cap ? -snap_cap : diff > snap_cap ? snap_cap : diff);
    *destination = (uint16_t)(body + step);
    if (riseaim_session_enabled) riseaim_session_note_snap(frame, 1);
    snap.wrote = true;
    snap.last_write = frame;
    snap.pending = abs(diff - step) > 32;
    uint64_t now = GetTickCount64();
    if (camera_diagnostics && (!snap.last_log || now - snap.last_log >= 1000)) {
        host->log("[riseaim/aimsnap] diff=%d step=%d frame=%llu ctx=%s\n", diff, step,
                  (unsigned long long)frame, ctx);
        snap.last_log = now;
    }
}

static void snap_entry(Cpu *c) {
    uint32_t p = c->r[0];
    snap_at(p, &U32(p + BODY_YAW));
    next_hook(c, BODY_TURN);
    if (valid_player(p)) {
        if (riseaim_session_enabled) riseaim_session_sample(p, 0);
        else if (riseaim_jump_enabled) riseaim_jump_sample(p, 0);
    }
}

static void install_snap(void) {
    if (!snap_cap) return;
    static const uint32_t entry[] = {0xe30114a4, 0xe7902001, 0xe30114a8, 0xe7901001};
    if (memcmp((const void *)GUEST(BODY_TURN), entry, sizeof entry) != 0 || !lookup(BODY_TURN)) {
        host->log("[riseaim] aimsnap: no verified dispatch site\n");
        return;
    }
    uint32_t handler = register_hook("riseaim:aimsnap", snap_entry);
    if (handler && set_outer(BODY_TURN, handler)) {
        snap_pc = BODY_TURN;
        host->log("[riseaim] aimsnap pc=0x%x cap_units=%d\n", snap_pc, snap_cap);
        return;
    }
    host->log("[riseaim] aimsnap: no verified dispatch site\n");
}

static _Thread_local uint32_t stopped_player;

static bool bind_mouse_queue(HMODULE exe) {
    if (!sym_bind_mousecam(exe, host ? host->log : NULL)) return false;
    image = (unsigned char *)exe;
    host_take_turn = g_riseaim_mousecam.take_turn ? g_riseaim_mousecam.take_turn : sym_mousecam_fallback_take_turn;
    host_aim_pitch_turn = g_riseaim_mousecam.aim_pitch_turn;
    return true;
}

static bool holding_aim(uint32_t p) {
    return InterlockedCompareExchange(&ready, 0, 0) && valid_player(p) &&
           weapon() == 4 && U8(p + 0x114c) && (U32(p + 0x13f4) & 0x8000);
}

static bool is_roll(uint32_t p) {
    return U16(p + 0x2506) == 1 && U16(p + 0x250a) == 6;
}

static bool compute_roll_yaw(uint32_t p, uint16_t *out_yaw) {
    const char *ctx = view_context ? view_context() : NULL;
    if (!ctx || strcmp(ctx, "FIELD") != 0) return false;
    if (!valid_player(p) || !holding_aim(p) || (U32(p + 0x4bc) & 0x2020)) return false;
    int32_t stick[4];
    uint64_t buttons;
    input_get(&buttons, stick);
    if (!stick[0] && !stick[1]) return false;
    uint32_t cam = resolve_cam(p);
    uint16_t aim_ref = cam ? (uint16_t)(U16(cam + 0x9dcu) ^ 0x8000u) : U16(p + AIM_YAW);
    int offset = (int)lround(atan2(-(double)stick[0], stick[1]) * (65536.0 / 6.283185307179586));
    *out_yaw = (uint16_t)(aim_ref + offset);
    return true;
}

static bool aimed_walk(uint32_t p) {
    return holding_aim(p) && U16(p + 0x2506) == 2 && U16(p + 0x250a) == 16;
}

static bool is_aim_shot_act(uint16_t st, uint16_t no) {
    return (st == 1 && (no == 0x2e || no == 0x2f)) ||
           (st == 0x10 && (no == 5 || no == 0x7c));
}

static bool is_crouch_fire(uint32_t p) {
    if (!crouch_no_wasd_cam || !InterlockedCompareExchange(&ready, 0, 0) || !valid_player(p))
        return false;
    const char *ctx = view_context ? view_context() : NULL;
    if (!ctx || strcmp(ctx, "FIELD") != 0 || weapon() != 4 || !U8(p + 0x114c))
        return false;
    if (U16(p + 0x2506) != 0x10u)
        return false;
    uint16_t no = U16(p + 0x250a);
    return no == 0x1cu || no == 0x1du || no == 0x1eu || no == 0x21u ||
           no == 0x62u || no == 0x63u || no == 0x64u;
}

static bool is_crouch_entry_act(uint16_t st, uint16_t no) {
    return st == 0x10u && (no == 0x59u || no == 0x5bu || no == 0x62u ||
                           no == 0x1au || no == 0x1cu);
}

static bool is_any_crouch_act(uint16_t st, uint16_t no) {
    return is_crouch_entry_act(st, no) ||
           (st == 0x10u && (no == 0x63u || no == 0x64u ||
                            no == 0x1du || no == 0x1eu || no == 0x21u));
}

// ---------------------------------------------------------------------------
// v1.1.2 camera helpers
// ---------------------------------------------------------------------------
#define RSTICK_DEADZONE 0.18f
#define RSTICK_YAW_DEG_PER_S 38.0f
#define RSTICK_PITCH_DEG_PER_S 26.0f
#define UNITS_PER_DEG (65536.0f / 360.0f)

// HBG shot recoil actions during which the guest never calls AIM_TURN or
// CAMERA_STICK (so mouse / right stick are ignored until recoil ends).
static bool is_shot_recoil_act(uint16_t st, uint16_t no) {
    return (st == 1 && no == 0x2f) ||
           (st == 0x10 && (no == 2 || no == 4 || no == 5 || no == 0x52 || no == 0x7c ||
                           no == 0x1d || no == 0x1e || no == 0x63 || no == 0x64));
}

static bool is_shot_continuation(uint16_t st0, uint16_t no0, uint16_t st1, uint16_t no1) {
    if (st0 != 0x10 || st1 != 0x10) return false;
    return (no0 == 5 && no1 == 0x7c) || (no0 == 0x1d && no1 == 0x1e) || (no0 == 0x63 && no1 == 0x64);
}

static struct {
    // Last frame outside a recoil action (the firing-instant reticle).
    bool snap_valid;
    uint32_t snap_player;
    uint16_t snap_aim_yaw;
    float snap_pitch, snap_pitch2;
    uint8_t snap_ammo;
    uint32_t snap_2ee4;
    // Current recoil.
    bool active, pending_spawn, logged;
    uint32_t player;
    uint16_t st, no;
    uint64_t start_frame, first_input_frame;
    uint8_t ammo_before;
    uint16_t fire_aim_yaw, muzzle_yaw;
    float fire_pitch, fire_pitch2;
    uint32_t fire_2ee4;
    int32_t pre_dyaw;
    float pre_pitch_deg;   // aim-pitch units (what the native AIM_TURN moved)
    int32_t pre_dpitch;    // camera 16-bit units (what apply_post_shot_camera moved)
} shot;
static uint32_t last_aim_mode;
static uint64_t last_post_shot_present;
static uint64_t last_rstick_log_ms;
static uint64_t last_sens_log_ms;
static int last_sens_log_mode = -1;
static float last_sens_log_val = -1.0f;
static uint64_t last_pad_aim_turn_present;
static float rest_cam_yaw, rest_cam_yawn, rest_cam_pit, rest_cam_pitn;
static float rest_aim_yaw;
static bool crouch_rstick_active;
static float dt_override;  // unit tests only
static float test_sens_override[3] = {0.0f, 0.0f, 0.0f}; // >0 overrides in unit tests

static const char *sens_mode_name(int mode) {
    if (mode == 2) return "CROUCH";
    if (mode == 1) return "AIM";
    return "CAM";
}

static float select_pad_sens(uint32_t p, int *out_mode) {
    int mode = 0;
    bool valid = valid_player(p);
    if (valid && is_any_crouch_act(U16(p + 0x2506), U16(p + 0x250a))) {
        mode = 2;
    } else if (valid && holding_aim(p)) {
        mode = 1;
    }
    if (out_mode) *out_mode = mode;

    float val = 1.0f;
    if (test_sens_override[mode] > 0.0f) {
        val = test_sens_override[mode];
    } else {
#ifndef AIM_STRAFE_TEST
        val = pad_config_sens(mode);
#endif
    }
    return val;
}

static bool mouse_pending_now(void) {
    if (!g_riseaim_mousecam.bound) return false;
    float dx = g_riseaim_mousecam.raw_x ? *g_riseaim_mousecam.raw_x : 0.0f;
    float dy = g_riseaim_mousecam.raw_y ? *g_riseaim_mousecam.raw_y : 0.0f;
    float tx = g_riseaim_mousecam.trail_x ? *g_riseaim_mousecam.trail_x : 0.0f;
    return (dx != 0.0f || dy != 0.0f || tx != 0.0f);
}

static bool read_rstick_raw(int32_t *rx, int32_t *ry) {
    int32_t s[4] = {0, 0, 0, 0};
    uint64_t b = 0;
    if (rx) *rx = 0;
    if (ry) *ry = 0;
    if (!input_get) return false;
    input_get(&b, s);
    if (rx) *rx = s[2];
    if (ry) *ry = s[3];
    return (s[2] != 0 || s[3] != 0);
}

static void log_sens_sample(int mode, float sens, int32_t rx, int32_t ry,
                            int32_t raw_dyaw, int32_t dyaw, uint16_t yaw_after) {
    if (!camera_diagnostics || !host || !host->log || !present) return;
    uint64_t now = GetTickCount64();
    bool changed = (mode != last_sens_log_mode) || (fabsf(sens - last_sens_log_val) >= 0.004f);
    if (changed || !last_sens_log_ms || now - last_sens_log_ms >= 200ull) {
        last_sens_log_ms = now;
        last_sens_log_mode = mode;
        last_sens_log_val = sens;
        host->log("[riseaim/sens] mode=%s value=%.2f rstick=(%d,%d) raw_dyaw=%d dyaw=%d yaw=%u frame=%llu\n",
                  sens_mode_name(mode), (double)sens, (int)rx, (int)ry,
                  (int)raw_dyaw, (int)dyaw, (unsigned)yaw_after,
                  (unsigned long long)*present);
    }
}

static uint8_t read_guest_cam_invert(void) {
    uint32_t gc_ptr = g_riseaim_syms.game_ctx;
    if (!gc_ptr || !guest_readable(gc_ptr, 4)) return 0;
    uint32_t gc = U32(gc_ptr);
    if (gc < 0x08000000u || gc > 0xf0000000u - 0x100u || (gc & 3) || !guest_readable(gc + 0x66u, 1)) return 0;
    return U8(gc + 0x66u);
}

static float guest_dt_seconds(uint32_t p) {
    if (dt_override > 0.0f) return dt_override;
    // p+0x1c is the guest's per-tick scale (1.0 at 30 fps, 0.5 at 60, 0.2 at 150).
    float step = (image && guest_readable(p + 0x1cu, 4)) ? F32(p + 0x1cu) : 0.5f;
    if (!(step >= 0.05f && step <= 4.0f)) step = 0.5f;
    return step * (1.0f / 30.0f);
}

static bool read_rstick(int32_t *rx, int32_t *ry, float *nx, float *ny) {
    int32_t s[4] = {0, 0, 0, 0};
    uint64_t b = 0;
    if (!input_get) return false;
    input_get(&b, s);
    if (rx) *rx = s[2];
    if (ry) *ry = s[3];
    float x = (float)s[2] / 32767.0f, y = (float)s[3] / 32767.0f;
    float m = sqrtf(x * x + y * y);
    if (m < RSTICK_DEADZONE) return false;
    float k = (m - RSTICK_DEADZONE) / (1.0f - RSTICK_DEADZONE);
    if (k > 1.0f) k = 1.0f;
    *nx = x / m * k;
    *ny = y / m * k;
    return true;
}

// Right-stick turn in 16-bit angle units for one frame. Same sign convention as
// the host's take_turn (mouse right / stick right = negative yaw delta).
static void rstick_turn_scaled(float nx, float ny, uint8_t inv, float dt, float sens,
                               int32_t *dyaw, int32_t *dpitch) {
    float yaw = -nx * RSTICK_YAW_DEG_PER_S * sens * UNITS_PER_DEG * dt;  // guest: turning right lowers yaw
    float pit = ny * RSTICK_PITCH_DEG_PER_S * sens * UNITS_PER_DEG * dt;
    if (inv & 2u) yaw = -yaw;
    if (inv & 1u) pit = -pit;
    *dyaw = (int32_t)lroundf(yaw);
    *dpitch = (int32_t)lroundf(pit);
}

static void apply_pitch(Cpu *c, uint32_t cam, uint32_t p, int32_t dpitch) {
    if (!dpitch) return;
    if (host_aim_pitch_turn && c) {
        Cpu tmp = *c;
        // mousecam's mode 1 is "lean only"; HBG quick aim is 0 and siege is 2.
        uint32_t mode = (last_aim_mode == 1u && !is_any_crouch_act(U16(p + 0x2506), U16(p + 0x250a))) ? 1u : 0u;
        host_aim_pitch_turn(&tmp, cam, p, mode, dpitch);
        return;
    }
    // Unit-test / unknown-host fallback: same 16-bit angle model.
    float deg = (float)dpitch / UNITS_PER_DEG;
    F32(p + 0x14b8u) += deg;
    F32(p + 0x14bcu) += deg;
    U32(cam + 0x9d8u) = (uint16_t)(U16(cam + 0x9d8u) + dpitch);
}

static void shot_track(uint32_t p, uint16_t st, uint16_t no, uint64_t frame) {
    bool rec = is_shot_recoil_act(st, no);
    if (!rec) {
        if (shot.active && shot.player == p && (shot.pre_dyaw || shot.pre_pitch_deg != 0.0f)) {
            // recoil ended before the bullet was seen leaving: let aim catch up
            U32(p + AIM_YAW) = (uint16_t)(U16(p + AIM_YAW) + shot.pre_dyaw);
            F32(p + 0x14b8u) += shot.pre_pitch_deg;
            F32(p + 0x14bcu) += shot.pre_pitch_deg;
        }
        if (shot.active && shot.player == p && snap_cap > 0 && holding_aim(p) &&
            !(U32(p + 0x4bc) & 0x2020) && !is_roll(p) && !is_any_crouch_act(st, no) &&
            U16(p + BODY_YAW) != U16(p + AIM_YAW)) {
            // The view was turned during recoil (body stayed put so the recoil
            // push is untouched); realign the body once recoil is over.
            snap.pending = true;
            snap.wrote = false;
            snap_at(p, &U32(p + BODY_YAW));
        }
        shot.snap_valid = true;
        shot.snap_player = p;
        shot.snap_aim_yaw = U16(p + AIM_YAW);
        shot.snap_pitch = F32(p + 0x14b8u);
        shot.snap_pitch2 = F32(p + 0x14bcu);
        shot.snap_ammo = guest_readable(p + 0x2b82u, 1) ? U8(p + 0x2b82u) : 0;
        shot.snap_2ee4 = guest_readable(p + 0x2ee4u, 4) ? U32(p + 0x2ee4u) : 0;
        shot.active = false;
        shot.pending_spawn = false;
        shot.pre_dyaw = 0; shot.pre_pitch_deg = 0.0f; shot.pre_dpitch = 0;
        return;
    }
    bool fresh = !shot.active || shot.player != p ||
                 (!is_shot_continuation(shot.st, shot.no, st, no) && (shot.st != st || shot.no != no));
    if (fresh) {
        bool have = shot.snap_valid && shot.snap_player == p;
        shot.active = true;
        shot.player = p;
        shot.logged = false;
        shot.start_frame = frame;
        shot.first_input_frame = 0;
        shot.fire_aim_yaw = have ? shot.snap_aim_yaw : U16(p + AIM_YAW);
        shot.fire_pitch = have ? shot.snap_pitch : F32(p + 0x14b8u);
        shot.fire_pitch2 = have ? shot.snap_pitch2 : F32(p + 0x14bcu);
        shot.muzzle_yaw = shot.fire_aim_yaw;
        shot.ammo_before = have ? shot.snap_ammo : (guest_readable(p + 0x2b82u, 1) ? U8(p + 0x2b82u) : 0);
        uint8_t ammo_now = guest_readable(p + 0x2b82u, 1) ? U8(p + 0x2b82u) : 0;
        shot.pending_spawn = ammo_now == shot.ammo_before && shot.ammo_before > 0;
        shot.fire_2ee4 = have ? shot.snap_2ee4 : (guest_readable(p + 0x2ee4u, 4) ? U32(p + 0x2ee4u) : 0);
        shot.pre_dyaw = 0; shot.pre_pitch_deg = 0.0f; shot.pre_dpitch = 0;
    }
    shot.st = st;
    shot.no = no;
    if (shot.pending_spawn) {
        uint8_t ammo_now = guest_readable(p + 0x2b82u, 1) ? U8(p + 0x2b82u) : 0;
        if (ammo_now != shot.ammo_before || frame - shot.start_frame > 24) {
            shot.pending_spawn = false;
            if (camera_diagnostics && host && host->log)
                host->log("[riseaim/cam] shot_spawn frame=%llu dt=%llu act=%x:%02x fire_yaw=%u aim_yaw=%u muzzle_yaw=%u\n",
                          (unsigned long long)frame, (unsigned long long)(frame - shot.start_frame),
                          (unsigned)st, (unsigned)no, (unsigned)shot.fire_aim_yaw,
                          (unsigned)U16(p + AIM_YAW), (unsigned)shot.muzzle_yaw);
        }
    }
}

// Per-frame shot bookkeeping (cheap; safe to call several times per present).
static void shot_frame_update(uint32_t p) {
    if (!InterlockedCompareExchange(&ready, 0, 0) || !present || !valid_player(p)) return;
    const char *ctx = view_context ? view_context() : NULL;
    if (!ctx || strcmp(ctx, "FIELD") != 0 || weapon() != 4 || !U8(p + 0x114c)) return;
    shot_track(p, U16(p + 0x2506), U16(p + 0x250a), *present);
}

// Once per present while a recoil action is running: consume mouse + right
// stick exactly as the aimed camera would, but keep aim yaw/pitch (what the
// bullet reads) frozen at the firing-instant reticle until the bullet exists.
static void apply_post_shot_camera(Cpu *c, uint32_t p, uint32_t cam) {
    if (!InterlockedCompareExchange(&ready, 0, 0) || !present || !valid_player(p)) return;
    uint64_t frame = *present;
    if (last_post_shot_present == frame) return;
    const char *ctx = view_context ? view_context() : NULL;
    if (!ctx || strcmp(ctx, "FIELD") != 0 || weapon() != 4 || !U8(p + 0x114c)) return;
    if ((U32(p + 0x4bc) & 0x2020) || !strafe_valid_cam_for(cam, p)) return;
    uint16_t st = U16(p + 0x2506), no = U16(p + 0x250a);
    shot_track(p, st, no, frame);
    if (!shot.active) return;
    if (last_turn_present >= frame || last_stick_present >= frame) return;
    last_post_shot_present = frame;

    int32_t mdyaw = 0, mdpitch = 0;
    uint8_t inv = read_guest_cam_invert();
    if (image && host_take_turn) {
        if (host_take_turn(inv, &mdyaw, &mdpitch)) {
            // keep the host's aim_turn happy once recoil ends
            sync_mousecam_runs();
        } else {
            mdyaw = mdpitch = 0;
        }
    }
    int32_t sdyaw = 0, sdpitch = 0, rx = 0, ry = 0;
    float nx = 0, ny = 0;
    float dt = guest_dt_seconds(p);
    int smode = 0;
    float ssens = select_pad_sens(p, &smode);
    if (read_rstick(&rx, &ry, &nx, &ny)) {
        rstick_turn_scaled(nx, ny, inv, dt, ssens, &sdyaw, &sdpitch);
        log_sens_sample(smode, ssens, rx, ry, sdyaw, sdyaw, U16(p + AIM_YAW));
    }
    int32_t dyaw = mdyaw + sdyaw, dpitch = mdpitch + sdpitch;
    if (!dyaw && !dpitch && (shot.pending_spawn || (!shot.pre_dyaw && shot.pre_pitch_deg == 0.0f && !shot.pre_dpitch))) return;

    uint16_t cam_before = U16(cam + 0x9dc), pitch_before = U16(cam + 0x9d8);
    bool lock_cam = holding_aim(p) || is_crouch_fire(p);
    if (shot.pending_spawn) {
        // Bullet has not left yet: only the camera view moves.
        shot.pre_dyaw += dyaw;
        shot.pre_dpitch += dpitch;
        if (lock_cam) {
            uint16_t view = (uint16_t)((shot.fire_aim_yaw + shot.pre_dyaw) ^ 0x8000u);
            U32(cam + 0x9e4) = view;
            U32(cam + 0x9ec) = view;
            U32(cam + 0x9dc) = view;
        } else {
            U32(cam + 0x9dc) = (uint16_t)(U16(cam + 0x9dc) + dyaw);
            U32(cam + 0x9ec) = (uint16_t)(U16(cam + 0x9ec) + dyaw);
            U32(cam + 0x9e4) = (uint16_t)(U16(cam + 0x9e4) + dyaw);
        }
        if (dpitch) {
            U32(cam + 0x9d8) = (uint16_t)(U16(cam + 0x9d8) + dpitch);
            if (!lock_cam) {
                int32_t cur = (int16_t)U16(cam + 0x9e8);
                int32_t nv = cur + dpitch;
                if (nv < -0x3f00) nv = -0x3f00;
                if (nv > 0x3f00) nv = 0x3f00;
                int32_t e0 = (int16_t)U16(cam + 0x9e0) - cur + nv;
                if (e0 < -0x3f00) e0 = -0x3f00;
                if (e0 > 0x3f00) e0 = 0x3f00;
                U32(cam + 0x9e8) = (uint16_t)nv;
                U32(cam + 0x9e0) = (uint16_t)e0;
            }
        }
    } else {
        // Bullet exists: aim yaw/pitch catch up (flush what the camera already did).
        int32_t flushed_yaw = shot.pre_dyaw;
        float flushed_pitch = shot.pre_pitch_deg;
        int32_t flushed_dpitch = shot.pre_dpitch;
        shot.pre_dyaw = 0; shot.pre_pitch_deg = 0.0f; shot.pre_dpitch = 0;
        if (flushed_pitch != 0.0f) {
            F32(p + 0x14b8u) += flushed_pitch;
            F32(p + 0x14bcu) += flushed_pitch;
        }
        if (flushed_dpitch) {
            // The eye already moved during the pre-spawn frames; only the hunter's
            // aim pitch has to catch up, so put the eye back after the host call.
            uint32_t eye = U32(cam + 0x9d8);
            apply_pitch(c, cam, p, flushed_dpitch);
            U32(cam + 0x9d8) = eye;
        }
        if (dyaw || flushed_yaw) {
            U32(p + AIM_YAW) = (uint16_t)(U16(p + AIM_YAW) + dyaw + flushed_yaw);
            if (lock_cam) {
                uint16_t view = (uint16_t)(U16(p + AIM_YAW) ^ 0x8000u);
                U32(cam + 0x9e4) = view;
                U32(cam + 0x9ec) = view;
                U32(cam + 0x9dc) = view;
            } else if (dyaw) {
                U32(cam + 0x9dc) = (uint16_t)(U16(cam + 0x9dc) + dyaw);
                U32(cam + 0x9ec) = (uint16_t)(U16(cam + 0x9ec) + dyaw);
                U32(cam + 0x9e4) = (uint16_t)(U16(cam + 0x9e4) + dyaw);
            }
        }
        if (dpitch) apply_pitch(c, cam, p, dpitch);
    }
    bool moved = U16(cam + 0x9dc) != cam_before || U16(cam + 0x9d8) != pitch_before;
    if (!shot.first_input_frame) shot.first_input_frame = frame;
    if (camera_diagnostics && !shot.logged && (dyaw || dpitch) && host && host->log) {
        shot.logged = true;
        host->log("[riseaim/cam] post_shot frame=%llu lock=%d lag_frames=%u act=%x:%02x src=%s dyaw=%d dpitch=%d fire_yaw=%u muzzle_yaw=%u pending=%d\n",
                  (unsigned long long)frame, moved ? 0 : 1,
                  (unsigned)(frame - shot.first_input_frame), (unsigned)st, (unsigned)no,
                  (mdyaw || mdpitch) ? ((sdyaw || sdpitch) ? "mouse+pad" : "mouse") : "pad",
                  (int)dyaw, (int)dpitch, (unsigned)shot.fire_aim_yaw, (unsigned)shot.muzzle_yaw,
                  shot.pending_spawn ? 1 : 0);
    }
}

// ---------------------------------------------------------------------------
// Camera jump monitor (aimed hold): prints [riseaim/cam] JUMP on a snap.
// ---------------------------------------------------------------------------
static struct {
    bool valid;
    uint64_t frame, last_log_ms;
    uint16_t yaw, cam_look;
} cam_mon;

static void cam_monitor(uint32_t p, uint32_t cam) {
    if (!host || !host->log || !present) return;
    uint16_t st = U16(p + 0x2506), no = U16(p + 0x250a);
    uint64_t frame = *present;
    if (!holding_aim(p) || (U32(p + 0x4bc) & 0x2020) || is_roll(p) || is_any_crouch_act(st, no) ||
        !strafe_valid_cam_for(cam, p)) {
        cam_mon.valid = false;
        return;
    }
    uint16_t cam_look = (uint16_t)(U16(cam + 0x9dcu) ^ 0x8000u);
    uint16_t yaw = U16(p + AIM_YAW);
    if (cam_mon.valid && frame > cam_mon.frame && frame - cam_mon.frame <= 8 &&
        !(snap.wrote && snap.last_write == frame)) {
        int dyaw = (int16_t)(yaw - cam_mon.yaw);
        int dcam = (int16_t)(cam_look - cam_mon.cam_look);
        int worst = abs(dyaw) >= abs(dcam) ? dyaw : dcam;
        uint64_t now = GetTickCount64();
        if (abs(worst) > 2000 && now - cam_mon.last_log_ms >= 250) {
            cam_mon.last_log_ms = now;
            host->log("[riseaim/cam] JUMP frame=%llu act=%x:%02x yaw_before=%u yaw_after=%u cam_look=%u body_yaw=%u delta=%d\n",
                      (unsigned long long)frame, (unsigned)st, (unsigned)no, (unsigned)cam_mon.yaw,
                      (unsigned)yaw, (unsigned)cam_look, (unsigned)U16(p + BODY_YAW), worst);
        } else if (aimed_walk(p) && now - cam_mon.last_log_ms >= 1000) {
            host->log("[riseaim/cam] strafe frame=%llu act=%x:%02x yaw_before=%u yaw_after=%u cam_look=%u body_yaw=%u delta=%d\n",
                      (unsigned long long)frame, (unsigned)st, (unsigned)no, (unsigned)cam_mon.yaw,
                      (unsigned)yaw, (unsigned)cam_look, (unsigned)U16(p + BODY_YAW), worst);
            cam_mon.last_log_ms = now;
        }
    }
    cam_mon.valid = true;
    cam_mon.frame = frame;
    cam_mon.yaw = yaw;
    cam_mon.cam_look = cam_look;
}

static struct {
    uint64_t last_present;
    int dir; /* 0=none, 1=UP, 2=DOWN, 3=LEFT, 4=RIGHT */
    uint16_t cam_yaw0, cam_pit0, aim0, st0, no0;
} dpad_obs;

static const char *dpad_dir_name(int d) {
    switch (d) {
    case 1: return "UP";
    case 2: return "DOWN";
    case 3: return "LEFT";
    case 4: return "RIGHT";
    default: return "NONE";
    }
}

static void dpad_cam_observe(uint32_t p, uint32_t cam) {
    if (!host || !host->log || !present || !input_get) return;
    uint64_t frame = *present;
    if (dpad_obs.last_present == frame) return;
    if (!valid_player(p) || !strafe_valid_cam_for(cam, p)) return;
    const char *ctx = view_context ? view_context() : NULL;
    if (!ctx || strcmp(ctx, "FIELD") != 0 || weapon() != 4) return;
    dpad_obs.last_present = frame;

    uint64_t btns = 0;
    int32_t st[4] = {0, 0, 0, 0};
    input_get(&btns, st);
    int dir = 0;
    if (!((btns >> 6) & 1ull)) { /* ignore when L/LB is held */
        if ((btns >> 13) & 1ull) dir = 1;      /* BTN_UP */
        else if ((btns >> 15) & 1ull) dir = 2; /* BTN_DOWN */
        else if ((btns >> 12) & 1ull) dir = 3; /* BTN_LEFT */
        else if ((btns >> 14) & 1ull) dir = 4; /* BTN_RIGHT */
    }
    if (dir != dpad_obs.dir) {
        if (dpad_obs.dir != 0) {
            uint16_t cy = U16(cam + 0x9e4), cp = U16(cam + 0x9e8), ay = U16(p + AIM_YAW);
            int dy = (int16_t)(cy - dpad_obs.cam_yaw0);
            int dp = (int16_t)(cp - dpad_obs.cam_pit0);
            int da = (int16_t)(ay - dpad_obs.aim0);
            host->log("[riseaim/cam] dpad=%s act=%x:%02x cam_before=%u/%u cam_after=%u/%u delta=%d/%d aim_before=%u aim_after=%u daim=%d frame=%llu\n",
                      dpad_dir_name(dpad_obs.dir), (unsigned)dpad_obs.st0, (unsigned)dpad_obs.no0,
                      (unsigned)dpad_obs.cam_yaw0, (unsigned)dpad_obs.cam_pit0,
                      (unsigned)cy, (unsigned)cp, dy, dp,
                      (unsigned)dpad_obs.aim0, (unsigned)ay, da, (unsigned long long)frame);
        }
        if (dir != 0) {
            dpad_obs.cam_yaw0 = U16(cam + 0x9e4);
            dpad_obs.cam_pit0 = U16(cam + 0x9e8);
            dpad_obs.aim0 = U16(p + AIM_YAW);
            dpad_obs.st0 = U16(p + 0x2506);
            dpad_obs.no0 = U16(p + 0x250a);
        }
        dpad_obs.dir = dir;
    }
}

static void align_crouch_yaw_to_camera(uint32_t p) {
    if (!InterlockedCompareExchange(&ready, 0, 0) || !valid_player(p)) return;
    const char *ctx = view_context ? view_context() : NULL;
    if (!ctx || strcmp(ctx, "FIELD") != 0 || weapon() != 4 || !U8(p + 0x114c)) return;
    if (U32(p + 0x4bc) & 0x2020) return;

    uint64_t frame = present ? *present : 0;
    if (snap.wrote && snap.last_write == frame) return;

    uint32_t cam = resolve_cam(p);
    if (!cam) return;

    uint16_t cam_look = (uint16_t)(U16(cam + 0x9dcu) ^ 0x8000u);
    uint16_t yaw_before = U16(p + BODY_YAW);
    uint16_t cam_back = (uint16_t)(cam_look ^ 0x8000u);

    U32(p + BODY_YAW) = cam_look;
    U32(p + AIM_YAW) = cam_look;
    U32(cam + 0x9e4) = cam_back;
    U32(cam + 0x9ec) = cam_back;
    U32(cam + 0x9dc) = cam_back;

    snap.wrote = true;
    snap.last_write = frame;
    snap.pending = false;

    int diff = (int16_t)(cam_look - yaw_before);
    if (camera_diagnostics && host && host->log) {
        host->log("[riseaim/crouchsnap] act=%x:%02x yaw_before=%u yaw_after=%u cam_look=%u diff=%d frame=%llu\n",
                  (unsigned)U16(p + 0x2506), (unsigned)U16(p + 0x250a),
                  (unsigned)yaw_before, (unsigned)cam_look, (unsigned)cam_look,
                  diff, (unsigned long long)frame);
    }
}

static void camera_stick(Cpu *c) {
    uint32_t cam = c->r[0];
    if (!image || cam < 0x08000000u || cam > 0xf0000000u - 0x1000u || (cam & 3) ||
        !guest_readable(cam + 0x85cu, 0x9f0u - 0x85cu)) {
        next_hook(c, CAMERA_STICK);
        return;
    }
    uint32_t p = U32(cam + 0x85c);
    if (strafe_valid_cam_for(cam, p)) {
        last_cam = cam;
        last_stick_present = *present;
    }
    if (!holding_aim(p) || (U32(p + 0x4bc) & 0x2020)) {
        float rx0 = riseaim_session_enabled ? RAW_X : 0.0f;
        bool crouch_free = valid_player(p) && is_crouch_fire(p) && !(U32(p + 0x4bc) & 0x2020);
        int32_t raw_rx = 0, raw_ry = 0;
        bool mouse_had = mouse_pending_now();
        bool rstick_raw = read_rstick_raw(&raw_rx, &raw_ry);
        bool rstick_only = rstick_raw && !mouse_had;
        uint16_t yaw_to0 = U16(cam + 0x9ec), yaw_now0 = U16(cam + 0x9e4);
        uint16_t pit_to0 = U16(cam + 0x9e8), pit_now0 = U16(cam + 0x9e0);
        next_hook(c, CAMERA_STICK);
        if (crouch_free) {
            // v1.1.2 / v1.1.4: apply proportional right-stick scaled by pad_crouch_sens
            // across the full stick range (replacing native >49% digital jump when mouse idle).
            int32_t rx = 0, ry = 0, dyaw = 0, dpitch = 0;
            float nx = 0.0f, ny = 0.0f;
            if (rstick_only && read_rstick(&rx, &ry, &nx, &ny)) {
                int smode = 2;
                float sens = select_pad_sens(p, &smode);
                int32_t base_dy = 0, base_dp = 0;
                rstick_turn_scaled(nx, ny, read_guest_cam_invert(), guest_dt_seconds(p), 1.0f, &base_dy, &base_dp);
                rstick_turn_scaled(nx, ny, read_guest_cam_invert(), guest_dt_seconds(p), sens, &dyaw, &dpitch);
                U32(cam + 0x9ec) = (uint16_t)(yaw_to0 + dyaw);
                U32(cam + 0x9e4) = (uint16_t)(yaw_now0 + dyaw);
                int32_t cur = (int16_t)pit_to0;
                int32_t nv = cur + dpitch;
                if (nv < -0x3f00) nv = -0x3f00;
                if (nv > 0x3f00) nv = 0x3f00;
                int32_t e0 = (int16_t)pit_now0 - cur + nv;
                if (e0 < -0x3f00) e0 = -0x3f00;
                if (e0 > 0x3f00) e0 = 0x3f00;
                U32(cam + 0x9e8) = (uint16_t)nv;
                U32(cam + 0x9e0) = (uint16_t)e0;
                log_sens_sample(smode, sens, rx, ry, base_dy, dyaw, U16(cam + 0x9ec));
                uint64_t now = GetTickCount64();
                if (camera_diagnostics && host && host->log && (!crouch_rstick_active || now - last_rstick_log_ms >= 250)) {
                    host->log("[riseaim/crouchcam] rstick=(%d,%d) applied=1 src=proportional sens=%.2f dyaw=%d dpitch=%d frame=%llu\n",
                              (int)rx, (int)ry, (double)sens, (int)dyaw, (int)dpitch,
                              (unsigned long long)*present);
                    last_rstick_log_ms = now;
                }
                crouch_rstick_active = true;
            } else if (!rstick_raw && crouch_rstick_active) {
                crouch_rstick_active = false;
                if (camera_diagnostics && host && host->log)
                    host->log("[riseaim/crouchcam] rstick=(0,0) applied=0 frame=%llu\n", (unsigned long long)*present);
            }
        } else if (rstick_only && valid_player(p) && weapon() == 4) {
            const char *ctx = view_context ? view_context() : NULL;
            if (ctx && strcmp(ctx, "FIELD") == 0) {
                int smode = 0;
                float sens = select_pad_sens(p, &smode);
                int16_t raw_dyaw = (int16_t)(U16(cam + 0x9ec) - yaw_to0);
                int16_t raw_dyaw_now = (int16_t)(U16(cam + 0x9e4) - yaw_now0);
                int16_t raw_dpit = (int16_t)(U16(cam + 0x9e8) - pit_to0);
                int16_t raw_dpit_now = (int16_t)(U16(cam + 0x9e0) - pit_now0);
                int32_t sdyaw = raw_dyaw;
                if (raw_dyaw || raw_dpit || raw_dyaw_now || raw_dpit_now) {
                    if (fabsf(sens - 1.0f) >= 0.004f) {
                        float fy = (float)raw_dyaw * sens + rest_cam_yaw;
                        sdyaw = (int32_t)lroundf(fy);
                        rest_cam_yaw = fy - (float)sdyaw;
                        float fyn = (float)raw_dyaw_now * sens + rest_cam_yawn;
                        int32_t sdyn = (int32_t)lroundf(fyn);
                        rest_cam_yawn = fyn - (float)sdyn;
                        U32(cam + 0x9ec) = (uint16_t)(yaw_to0 + sdyaw);
                        U32(cam + 0x9e4) = (uint16_t)(yaw_now0 + sdyn);

                        float fp = (float)raw_dpit * sens + rest_cam_pit;
                        int32_t sdp = (int32_t)lroundf(fp);
                        rest_cam_pit = fp - (float)sdp;
                        float fpn = (float)raw_dpit_now * sens + rest_cam_pitn;
                        int32_t sdpn = (int32_t)lroundf(fpn);
                        rest_cam_pitn = fpn - (float)sdpn;
                        int32_t npt = (int16_t)pit_to0 + sdp;
                        if (npt < -0x3f00) npt = -0x3f00;
                        if (npt > 0x3f00) npt = 0x3f00;
                        int32_t npn = (int16_t)pit_now0 + sdpn;
                        if (npn < -0x3f00) npn = -0x3f00;
                        if (npn > 0x3f00) npn = 0x3f00;
                        U32(cam + 0x9e8) = (uint16_t)npt;
                        U32(cam + 0x9e0) = (uint16_t)npn;
                    }
                    log_sens_sample(smode, sens, raw_rx, raw_ry, raw_dyaw, sdyaw, U16(cam + 0x9ec));
                }
            }
        } else if (!rstick_raw) {
            rest_cam_yaw = rest_cam_yawn = rest_cam_pit = rest_cam_pitn = 0.0f;
        }
        if (riseaim_session_enabled) riseaim_session_add_mouse_dx(*present, rx0 - RAW_X);
        if (valid_player(p)) {
            if (camera_diagnostics) dpad_cam_observe(p, cam);
            if (riseaim_session_enabled) riseaim_session_sample(p, cam);
            else if (riseaim_jump_enabled) riseaim_jump_sample(p, cam);
        }
        return;
    }
    if (riseaim_session_enabled) riseaim_session_add_mouse_dx(*present, RAW_X);
    int32_t aim_rx = 0, aim_ry = 0;
    bool aim_mouse_had = mouse_pending_now();
    bool aim_rstick_only = read_rstick_raw(&aim_rx, &aim_ry) && !aim_mouse_had;
    uint16_t cam_before = U16(cam + 0x9e4);
    uint16_t aim_before = U16(p + AIM_YAW);
    uint16_t eye_before = U16(cam + 0x9dc);
    uint16_t pit_to_before = U16(cam + 0x9e8);
    uint16_t pit_now_before = U16(cam + 0x9e0);
    int aim_smode = 1;
    float aim_sens = aim_rstick_only ? select_pad_sens(p, &aim_smode) : 1.0f;
    next_hook(c, CAMERA_STICK);
    int16_t dcam = (int16_t)(U16(cam + 0x9e4) - cam_before);
    int16_t daim = (int16_t)(U16(p + AIM_YAW) - aim_before);
    int16_t deye = (int16_t)(U16(cam + 0x9dc) - eye_before);
    bool raising = U16(p + 0x2506) == 1 && U16(p + 0x250a) == 0x2d;
    if (aimed_walk(p) && aim_rstick_only && last_pad_aim_turn_present == *present) {
        /* v1.1.4 fix: during aimed walk (2:16), AIM_TURN already applied the scaled right-stick
           turn this frame. Do NOT add CAMERA_STICK's right-stick dcam a second time! */
        uint16_t want_back = (uint16_t)(aim_before ^ 0x8000u);
        if (U16(p + AIM_YAW) != aim_before) U32(p + AIM_YAW) = aim_before;
        if (U16(cam + 0x9e4) != want_back) U32(cam + 0x9e4) = want_back;
        if (U16(cam + 0x9ec) != want_back) U32(cam + 0x9ec) = want_back;
        if (U16(cam + 0x9dc) != want_back) U32(cam + 0x9dc) = want_back;
        U32(cam + 0x9e8) = pit_to_before;
        U32(cam + 0x9e0) = pit_now_before;
    } else if (aimed_walk(p) || (raising && snap_cap > 0)) {
        int32_t use_dcam = dcam;
        if (aim_rstick_only && dcam && fabsf(aim_sens - 1.0f) >= 0.004f) {
            float fy = (float)dcam * aim_sens + rest_aim_yaw;
            use_dcam = (int32_t)lroundf(fy);
            rest_aim_yaw = fy - (float)use_dcam;
            log_sens_sample(aim_smode, aim_sens, aim_rx, aim_ry, dcam, use_dcam, (uint16_t)(aim_before + use_dcam));
        }
        uint16_t want_aim = (uint16_t)(aim_before + use_dcam);
        uint16_t want_back = (uint16_t)(want_aim ^ 0x8000u);
        if (U16(p + AIM_YAW) != want_aim) U32(p + AIM_YAW) = want_aim;
        if (U16(cam + 0x9e4) != want_back) U32(cam + 0x9e4) = want_back;
        if (U16(cam + 0x9ec) != want_back) U32(cam + 0x9ec) = want_back;
        if (U16(cam + 0x9dc) != want_back) U32(cam + 0x9dc) = want_back;
    } else if (raising && dcam) {
        if (daim != dcam) U32(p + AIM_YAW) = (uint16_t)(aim_before + dcam);
        if (deye != dcam) U32(cam + 0x9dc) = (uint16_t)(eye_before + dcam);
    }
    if (riseaim_session_enabled) riseaim_session_sample(p, cam);
    else if (riseaim_jump_enabled) riseaim_jump_sample(p, cam);
}

static bool protect_aim_heading(uint32_t p) {
    if (!holding_aim(p) || (U32(p + 0x4bc) & 0x2020)) return false;
    uint16_t st = U16(p + 0x2506), no = U16(p + 0x250a);
    // v1.1.2: protect the camera heading in every aimed action (ledge steps,
    // stop/transition actions, reload...). Aimed roll and crouch fire own their yaw.
    return !is_roll(p) && !is_any_crouch_act(st, no);
}

static void stick_heading(Cpu *c) {
    uint32_t p = c->r[0];
    if (!protect_aim_heading(p)) {
        next_hook(c, STICK_HEADING);
        return;
    }
    snap_at(p, &U32(p + BODY_YAW));
    uint32_t before = U32(p + AIM_YAW);
    next_hook(c, STICK_HEADING);
    U32(p + AIM_YAW) = before;
}

static void aim_turn(Cpu *c) {
    uint32_t p = c->r[0];
    if (present && p >= 0x08000000u && p < 0xf0000000u && !(p & 3)) last_turn_present = *present;
    last_aim_mode = c->r[1];
    if (holding_aim(p)) {
        observe(SEEN_AIM);
        snap_at(p, &U32(p + BODY_YAW));
    }
    if (aimed_walk(p)) {
        uint32_t cam = resolve_cam(p);
        uint16_t aim_before = U16(p + AIM_YAW);
        float pit_before = F32(p + 0x14b8u);
        int32_t aw_rx = 0, aw_ry = 0;
        bool aw_mouse_had = mouse_pending_now();
        bool aw_rstick_only = read_rstick_raw(&aw_rx, &aw_ry) && !aw_mouse_had;
        int smode = 1;
        float sens = aw_rstick_only ? select_pad_sens(p, &smode) : 1.0f;
        float rx0 = (riseaim_session_enabled && image) ? RAW_X : 0.0f;
        next_hook(c, AIM_TURN);
        if (riseaim_session_enabled && image) riseaim_session_add_mouse_dx(*present, rx0 - RAW_X);
        int16_t raw_daim = (int16_t)(U16(p + AIM_YAW) - aim_before);
        float raw_dpit = F32(p + 0x14b8u) - pit_before;
        int32_t daim = raw_daim;
        if (aw_rstick_only) {
            last_pad_aim_turn_present = *present;
            if ((raw_daim || raw_dpit != 0.0f) && fabsf(sens - 1.0f) >= 0.004f) {
                float fy = (float)raw_daim * sens + rest_aim_yaw;
                daim = (int32_t)lroundf(fy);
                rest_aim_yaw = fy - (float)daim;
                U32(p + AIM_YAW) = (uint16_t)(aim_before + daim);
                float np = pit_before + raw_dpit * sens;
                if (np < -100.0f) np = -100.0f;
                if (np > 100.0f) np = 100.0f;
                F32(p + 0x14b8u) = np;
                F32(p + 0x14bcu) = np;
            }
            if (raw_daim || raw_dpit != 0.0f) {
                log_sens_sample(smode, sens, aw_rx, aw_ry, raw_daim, daim, U16(p + AIM_YAW));
            }
        } else {
            rest_aim_yaw = 0.0f;
        }
        if (daim && cam) {
            U32(cam + 0x9e4) = (uint16_t)(U16(cam + 0x9e4) + daim);
            U32(cam + 0x9ec) = (uint16_t)(U16(cam + 0x9ec) + daim);
        }
        return;
    }
    if (is_crouch_fire(p)) {
        // Crouch fire (Siege Mode): the left stick / WASD must not turn the aim,
        // but the right stick must (v1.1.2/v1.1.4), scaled by pad_crouch_sens.
        // mousecam's post-hook turn is untouched.
        uint32_t yaw_before = U16(p + AIM_YAW);
        int32_t rx = 0, ry = 0, dyaw = 0, dpitch = 0;
        float nx = 0.0f, ny = 0.0f, dpitch_deg = 0.0f;
        int smode = 2;
        float sens = select_pad_sens(p, &smode);
        bool rs = read_rstick(&rx, &ry, &nx, &ny);
        if (rs) {
            int32_t base_dy = 0, base_dp = 0;
            rstick_turn_scaled(nx, ny, read_guest_cam_invert(), guest_dt_seconds(p), 1.0f, &base_dy, &base_dp);
            rstick_turn_scaled(nx, ny, read_guest_cam_invert(), guest_dt_seconds(p), sens, &dyaw, &dpitch);
            dpitch_deg = (float)dpitch / UNITS_PER_DEG;
            c->r[2] = (uint16_t)(yaw_before + dyaw);
            c->r[3] = 1u;
            c->v.f[0] = dpitch_deg * 2.0f;
            log_sens_sample(smode, sens, rx, ry, base_dy, dyaw, (uint16_t)(yaw_before + dyaw));
        } else {
            c->r[2] = yaw_before;
            c->r[3] = 0;
            c->v.f[0] = 0.0f;
        }
        uint64_t now = GetTickCount64();
        if (camera_diagnostics && host && host->log && present &&
            ((rs && (!crouch_rstick_active || now - last_rstick_log_ms >= 250)) ||
             (!rs && crouch_rstick_active))) {
            host->log("[riseaim/crouchcam] rstick=(%d,%d) applied=%d sens=%.2f dyaw=%d dpitch=%.3f yaw=%u frame=%llu\n",
                      (int)rx, (int)ry, rs ? 1 : 0, (double)sens, (int)dyaw, (double)dpitch_deg,
                      (unsigned)yaw_before, (unsigned long long)*present);
            last_rstick_log_ms = now;
        }
        crouch_rstick_active = rs;
    }
    if (image && valid_player(p) && holding_aim(p) && last_stick_present < *present) {
        // camera_stick did not run this present (e.g. just stopped from 2:16 to 1:46);
        // keep mhgurecomp's aim_turn from skipping one frame and surging on the next.
        sync_mousecam_runs();
    }
    float rx0 = (riseaim_session_enabled && image) ? RAW_X : 0.0f;
    // v1.1.2: while the bullet has not left the barrel the native turn (mouse and
    // right stick) moves the view, but the aim yaw/pitch the bullet reads stays at
    // the firing-instant reticle; the difference is replayed after the spawn.
    uint32_t cam_h = resolve_cam(p);
    uint16_t hold_st = valid_player(p) ? U16(p + 0x2506) : 0, hold_no = valid_player(p) ? U16(p + 0x250a) : 0;
    bool hold = valid_player(p) && shot.active && shot.pending_spawn && shot.player == p &&
                is_shot_recoil_act(hold_st, hold_no);
    bool stat_aim_pad = false;
    int32_t st_rx = 0, st_ry = 0;
    int st_smode = 1;
    float st_sens = 1.0f;
    uint16_t st_y0 = 0;
    float st_p0 = 0.0f;
    if (valid_player(p) && holding_aim(p) && !is_crouch_fire(p)) {
        stat_aim_pad = read_rstick_raw(&st_rx, &st_ry) && !mouse_pending_now();
        if (stat_aim_pad) {
            st_sens = select_pad_sens(p, &st_smode);
            st_y0 = U16(p + AIM_YAW);
            st_p0 = F32(p + 0x14b8u);
        }
    }
    uint16_t y0 = hold ? U16(p + AIM_YAW) : 0;
    float p0 = hold ? F32(p + 0x14b8u) : 0.0f, p1 = hold ? F32(p + 0x14bcu) : 0.0f;
    uint16_t cam0 = (valid_player(p) && cam_h) ? U16(cam_h + 0x9dc) : 0;
    next_hook(c, AIM_TURN);
    if (riseaim_session_enabled && image) riseaim_session_add_mouse_dx(*present, rx0 - RAW_X);
    if (stat_aim_pad) {
        last_pad_aim_turn_present = *present;
        int16_t raw_dy = (int16_t)(U16(p + AIM_YAW) - st_y0);
        float raw_dp = F32(p + 0x14b8u) - st_p0;
        int32_t sdy = raw_dy;
        if ((raw_dy || raw_dp != 0.0f) && fabsf(st_sens - 1.0f) >= 0.004f) {
            float fy = (float)raw_dy * st_sens + rest_aim_yaw;
            sdy = (int32_t)lroundf(fy);
            rest_aim_yaw = fy - (float)sdy;
            U32(p + AIM_YAW) = (uint16_t)(st_y0 + sdy);
            float np = st_p0 + raw_dp * st_sens;
            if (np < -100.0f) np = -100.0f;
            if (np > 100.0f) np = 100.0f;
            F32(p + 0x14b8u) = np;
            F32(p + 0x14bcu) = np;
        }
        if (raw_dy || raw_dp != 0.0f) {
            log_sens_sample(st_smode, st_sens, st_rx, st_ry, raw_dy, sdy, U16(p + AIM_YAW));
        }
    }
    if (hold && valid_player(p)) {
        int16_t dy = (int16_t)(U16(p + AIM_YAW) - y0);
        float dpit = F32(p + 0x14b8u) - p0;
        shot.pre_dyaw += dy;
        shot.pre_pitch_deg += dpit;
        U32(p + AIM_YAW) = y0;
        F32(p + 0x14b8u) = p0;
        F32(p + 0x14bcu) = p1;
    }
    if (valid_player(p) && cam_h && shot.active && shot.player == p &&
        is_shot_recoil_act(hold_st, hold_no) && last_post_shot_present != *present) {
        int dcam = (int16_t)(U16(cam_h + 0x9dc) - cam0);
        if (dcam && !shot.first_input_frame) shot.first_input_frame = *present;
        if (dcam && !shot.logged && camera_diagnostics && host && host->log) {
            shot.logged = true;
            host->log("[riseaim/cam] post_shot frame=%llu lock=0 lag_frames=%u act=%x:%02x src=native dyaw=%d fire_yaw=%u muzzle_yaw=%u pending=%d\n",
                      (unsigned long long)*present, (unsigned)(*present - shot.first_input_frame),
                      (unsigned)hold_st, (unsigned)hold_no, dcam, (unsigned)shot.fire_aim_yaw,
                      (unsigned)shot.muzzle_yaw, shot.pending_spawn ? 1 : 0);
        }
    }
}

static void aim_camera(Cpu *c) {
    uint32_t cam = c->r[0];
    if (cam < 0x08000000u || cam >= 0xf0000000u || (cam & 3) || !guest_readable(cam + 0x85cu, 4)) {
        next_hook(c, AIM_CAMERA);
        return;
    }
    uint32_t p = U32(cam + 0x85c);
    if (strafe_valid_cam_for(cam, p)) last_cam = cam;
    if (valid_player(p) && holding_aim(p))
        snap_at(p, &U32(p + BODY_YAW));
    bool rolling = valid_player(p) && is_roll(p) && strafe_valid_cam_for(cam, p);
    uint32_t roll_e4 = 0, roll_ec = 0, roll_dc = 0;
    if (rolling) {
        roll_e4 = U32(cam + 0x9e4);
        roll_ec = U32(cam + 0x9ec);
        roll_dc = U32(cam + 0x9dc);
    }
    shot_frame_update(p);
    bool siege_pending = valid_player(p) && shot.active && shot.pending_spawn && shot.player == p && is_crouch_fire(p);
    next_hook(c, AIM_CAMERA);
    if (rolling) {
        U32(cam + 0x9e4) = roll_e4;
        U32(cam + 0x9ec) = roll_ec;
        U32(cam + 0x9dc) = roll_dc;
    } else if (valid_player(p) && (holding_aim(p) || siege_pending) && strafe_valid_cam_for(cam, p) && !(U32(p + 0x4bc) & 0x2020)) {
        uint16_t st = U16(p + 0x2506), no = U16(p + 0x250a);
        bool raising = st == 1 && no == 0x2d;
        bool in_aim_act = (holding_aim(p) && (aimed_walk(p) || raising || is_aim_shot_act(st, no))) || siege_pending;
        if (in_aim_act) {
            if (raising && snap_cap <= 0) {
                uint16_t look = (uint16_t)(U16(cam + 0x9dc) ^ 0x8000u);
                U32(p + AIM_YAW) = look;
                U32(cam + 0x9ec) = U16(cam + 0x9dc);
            } else {
                uint16_t view_yaw = U16(p + AIM_YAW);
                // v1.1.2: before the bullet leaves, the view may already have turned.
                if (shot.active && shot.pending_spawn && shot.player == p && is_shot_recoil_act(st, no))
                    view_yaw = (uint16_t)(view_yaw + shot.pre_dyaw);
                uint16_t want_back = (uint16_t)(view_yaw ^ 0x8000u);
                if (U16(cam + 0x9e4) != want_back) U32(cam + 0x9e4) = want_back;
                if (U16(cam + 0x9ec) != want_back) U32(cam + 0x9ec) = want_back;
                if (U16(cam + 0x9dc) != want_back) U32(cam + 0x9dc) = want_back;
            }
        }
    }
    if (valid_player(p) && strafe_valid_cam_for(cam, p)) {
        apply_post_shot_camera(c, p, cam);
        if (camera_diagnostics) {
            cam_monitor(p, cam);
            dpad_cam_observe(p, cam);
        }
    }
    if (valid_player(p)) {
        if (riseaim_session_enabled) riseaim_session_sample(p, cam);
        else if (riseaim_jump_enabled) riseaim_jump_sample(p, cam);
    }
}

static void set_action(Cpu *c) {
    uint32_t p = c->r[0];
    bool was_walk = valid_player(p) && U16(p + 0x2506) == 2 && U16(p + 0x250a) == 16;
    bool was_crouch = valid_player(p) && is_any_crouch_act(U16(p + 0x2506), U16(p + 0x250a));
    if (p == stopped_player) stopped_player = 0;
    // The zero-stick branch at 4e5bc4 requests 1:30 (hex), leaving aim.
    // Re-enter the stationary aimed action used before the first strafe.
    // Preserve aim_pitch (+0x14B8/+0x14BC) and +0x638 because 4ab760/73a45c
    // reset them to 0 on 1:0x2e entry while eye_pitch stays tilted.
    bool preserve_pitch = false;
    float saved_pitch = 0.0f, saved_pitch2 = 0.0f, saved_blend = 0.0f;
    if (c->r[1] == 1 && c->r[2] == 0x30 && c->r[3] == 1 && aimed_walk(p)) {
        // v1.1.2: the guest asks for 1:30 whenever its stick magnitude dips below
        // ~49% (analog sticks pass through this constantly), not only at zero.
        // Staying in the stationary aimed action keeps LT's heading protection.
        c->r[2] = 0x2e;
        c->r[3] = 0;
        stopped_player = p;
        preserve_pitch = true;
        saved_pitch = F32(p + 0x14b8u);
        saved_pitch2 = F32(p + 0x14bcu);
        saved_blend = F32(p + 0x638u);
    }
    next_hook(c, SET_ACTION);
    if (preserve_pitch) {
        F32(p + 0x14b8u) = saved_pitch;
        F32(p + 0x14bcu) = saved_pitch2;
        F32(p + 0x638u) = saved_blend;
    }
    if (!was_crouch && valid_player(p) &&
        is_crouch_entry_act(U16(p + 0x2506), U16(p + 0x250a))) {
        align_crouch_yaw_to_camera(p);
    }
    if (valid_player(p) && holding_aim(p))
        snap_at(p, &U32(p + BODY_YAW));
    if (was_walk && image && valid_player(p) && holding_aim(p) && last_stick_present < *present &&
        (U16(p + 0x2506) != 2 || U16(p + 0x250a) != 16)) {
        sync_mousecam_runs();
    }
}

static void set_action_vt(Cpu *c) {
    uint32_t p = c->r[0];
    bool was_roll = valid_player(p) && is_roll(p);
    bool was_crouch = valid_player(p) && is_any_crouch_act(U16(p + 0x2506), U16(p + 0x250a));
    bool set_roll_yaw = false;
    uint16_t roll_yaw = 0;
    if (c->r[1] == 1 && c->r[2] == 6)
        set_roll_yaw = compute_roll_yaw(p, &roll_yaw);
    bool keep_pitch = !set_roll_yaw && valid_player(p) && aimed_walk(p) &&
                      !(U32(p + 0x4bc) & 0x2020) &&
                      is_aim_shot_act((uint16_t)c->r[1], (uint16_t)c->r[2]);
    uint32_t p_b8 = 0, p_bc = 0, p_638 = 0;
    if (keep_pitch) {
        p_b8 = U32(p + 0x14b8);
        p_bc = U32(p + 0x14bc);
        p_638 = U32(p + 0x638);
    }
    next_hook(c, SET_ACTION_VT);
    if (set_roll_yaw) {
        U32(p + BODY_YAW) = roll_yaw;
        U32(p + AIM_YAW) = roll_yaw;
    } else if (was_roll && valid_player(p) && holding_aim(p) && !is_roll(p)) {
        snap.pending = true;
        snap.wrote = false;
        snap_at(p, &U32(p + BODY_YAW));
    } else if (keep_pitch && valid_player(p) && holding_aim(p) && !(U32(p + 0x4bc) & 0x2020)) {
        U32(p + 0x14b8) = p_b8;
        U32(p + 0x14bc) = p_bc;
        U32(p + 0x638) = p_638;
    }
    if (!was_crouch && valid_player(p) &&
        is_crouch_entry_act(U16(p + 0x2506), U16(p + 0x250a))) {
        align_crouch_yaw_to_camera(p);
    }
}

// Firing while moving under aim enters action 1:47 (0x1:0x2f -> HBG_AIM_ACT), which
// calls 0x4a02c4 during the right-shoulder aim camera and overwrites AIM_YAW/+0x14b8
// with the parallaxed cam->target - cam->eye vector (+984 units leftward yaw).
// Preserve the caller's pre-shot aim yaw and pitch so moving shots stay lock-aligned.
static void hbg_aim_act(Cpu *c) {
    uint32_t p = c->r[0];
    bool keep = valid_player(p) && holding_aim(p) && !(U32(p + 0x4bc) & 0x2020) &&
                U16(p + 0x2506) == 1 && U16(p + 0x250a) == 0x2f;
    uint32_t aim_yaw = 0, p_b8 = 0, p_bc = 0;
    if (keep) {
        aim_yaw = U32(p + AIM_YAW);
        p_b8 = U32(p + 0x14b8);
        p_bc = U32(p + 0x14bc);
    }
    next_hook(c, HBG_AIM_ACT);
    if (keep && valid_player(p) && holding_aim(p) && !(U32(p + 0x4bc) & 0x2020) &&
        U16(p + 0x2506) == 1 && U16(p + 0x250a) == 0x2f) {
        U32(p + AIM_YAW) = aim_yaw;
        U32(p + 0x14b8) = p_b8;
        U32(p + 0x14bc) = p_bc;
    }
    // v1.1.2: entering the shot state arms a 12.0 cool-down at p+0x27b4 that makes
    // the aim driver (0x4a07a8) return early, so neither mouse nor right stick can
    // turn the view for the whole recoil. Clearing it hands input back immediately;
    // the recoil animation and root motion do not read it.
    if (valid_player(p) && guest_readable(p + 0x27b4u, 4) && U8(p + 0x114c) &&
        !(U32(p + 0x4bc) & 0x2020) &&
        (is_shot_recoil_act(U16(p + 0x2506), U16(p + 0x250a)) ||
         (U16(p + 0x2506) == 1 && U16(p + 0x250a) == 0x2e && holding_aim(p))))
        F32(p + 0x27b4u) = 0.0f;
}

static bool stationary_blend(uint32_t p) {
    if (!stopped_player || p != stopped_player) return false;
    if (holding_aim(p) && U16(p + 0x2506) == 1 && U16(p + 0x250a) == 0x2e)
        return true;
    stopped_player = 0;
    return false;
}

static bool movement_basis(uint32_t p, uint16_t *basis) {
    /* AIM_TURN's second argument selects camera behaviour. Non-zero
       modes are also valid during a 2:16 aimed walk. Let the actual
       player action and effective movement input determine the basis. */
    if (!aimed_walk(p) || (U32(p + 0x4bc) & 0x2020)) return false;
    observe(SEEN_WALK);
    int32_t stick[4];
    uint64_t buttons;
    input_get(&buttons, stick); // effective remapped movement, Y positive forward
    if (!stick[0] && !stick[1]) return false;
    int offset = (int)lround(atan2(-(double)stick[0], stick[1]) * (65536.0 / 6.283185307179586));
    *basis = (uint16_t)(U32(p + AIM_YAW) + offset);
    if (stick[0]) observe(SEEN_LATERAL);
    return true;
}

static void root_motion(Cpu *c) {
    uint32_t p = c->r[0];
    if (stationary_blend(p)) {
        // The old walk clip still contributes translation while blending
        // into idle. Consume its update and retain its vertical component.
        float x = F32(p + 0x40), z = F32(p + 0x48);
        next_hook(c, ROOT_MOTION);
        F32(p + 0x40) = x;
        F32(p + 0x48) = z;
        return;
    }
    uint16_t basis;
    if (!movement_basis(p, &basis)) {
        next_hook(c, ROOT_MOTION);
        return;
    }
    uint32_t body = U32(p + BODY_YAW);
    // 73a6f8 reads this basis. The original writer retains root-motion
    // weights, scaling and vertical displacement. Restore before returning.
    observe(SEEN_ROOT);
    U32(p + BODY_YAW) = basis;
    next_hook(c, ROOT_MOTION);
    U32(p + BODY_YAW) = body;
}

static void anim_motion_apply(Cpu *c) {
    uint32_t p = c->r[0];
    bool stationary = stationary_blend(p);
    uint16_t basis = 0;
    if ((!stationary && !movement_basis(p, &basis)) || (U32(p + 0x4bc) & 0x2020)) {
        next_hook(c, ANIM_MOTION);
        return;
    }
    float x = F32(p + 0x40), z = F32(p + 0x48);
    int16_t angle = (int16_t)(basis - U16(p + BODY_YAW));
    next_hook(c, ANIM_MOTION);
    // B55AA0/B55AA8 apply the animated delta using the model quaternion.
    // EE0/EE8 retain exactly that delta. Changing its horizontal basis
    // after evaluation leaves the skeleton and vertical motion intact.
    float dx = F32(p + 0xee0), dz = F32(p + 0xee8);
    if ((!stationary && !angle) || (dx == 0 && dz == 0) || (U32(p + 0x4bc) & 0x2020) ||
        x + dx != F32(p + 0x40) || z + dz != F32(p + 0x48)) return;
    float mx = 0, mz = 0;
    if (!stationary) {
        observe(SEEN_ROTATION);
        double radians = angle * (6.283185307179586 / 65536.0);
        double sn = sin(radians), cs = cos(radians);
        mx = (float)(cs * dx + sn * dz);
        mz = (float)(cs * dz - sn * dx);
    }
    F32(p + 0xee0) = mx;
    F32(p + 0xee8) = mz;
    F32(p + 0x40) = x + mx;
    F32(p + 0x48) = z + mz;
}

static void anim_motion(Cpu *c) {
    uint32_t p = c->r[0];
    anim_motion_apply(c);
    if (valid_player(p)) {
        // Fallback for recoil frames where the guest skips AIM_CAMERA as well.
        uint32_t cam = resolve_cam(p);
        if (cam) {
            shot_frame_update(p);
            apply_post_shot_camera(c, p, cam);
        }
        if (riseaim_session_enabled) riseaim_session_sample(p, 0);
        else if (riseaim_jump_enabled) riseaim_jump_sample(p, 0);
    }
}

static void reticle_mode(Cpu *c) {
    uint32_t p = c->r[0];
    next_hook(c, HBG_RETICLE_MODE);
    // Quick Aim Type 2 (options+0x67 == 1) normally returns 0 during 2:16 walked
    // aim, switching the reticle from 0x4a740c (aim/bullet ray) to 0x4a02c4
    // (camera center) and causing a ~75px screen jump whenever starting/stopping.
    if (aimed_walk(p) && !(U32(p + 0x4bc) & 0x2020))
        c->r[0] = 1;
}

static void muzzle_pos(Cpu *c) {
    uint32_t p = c->r[0];
    if (valid_player(p) && shot.active && shot.player == p &&
        is_shot_recoil_act(U16(p + 0x2506), U16(p + 0x250a))) {
        // Bullet origin / direction come from the firing-instant reticle, whatever
        // the camera has done since. (aim yaw/pitch are already held while pending;
        // this makes it explicit for the call itself.)
        uint32_t s_yaw = U32(p + AIM_YAW), s_b8 = U32(p + 0x14b8), s_bc = U32(p + 0x14bc);
        uint32_t s_2ee4 = guest_readable(p + 0x2ee4u, 4) ? U32(p + 0x2ee4u) : 0;
        bool locked = shot.pending_spawn;
        if (locked) {
            U32(p + AIM_YAW) = shot.fire_aim_yaw;
            F32(p + 0x14b8u) = shot.fire_pitch;
            F32(p + 0x14bcu) = shot.fire_pitch2;
            // siege reads its yaw from +0x2ee4 (0x13893ec): pin it to the firing instant too
            if (guest_readable(p + 0x2ee4u, 4) && shot.fire_2ee4) U32(p + 0x2ee4u) = shot.fire_2ee4;
        }
        shot.muzzle_yaw = U16(p + AIM_YAW);
        if (camera_diagnostics && host && host->log && present && shot.first_input_frame) {
            static uint64_t last_muzzle_log;
            if (last_muzzle_log != shot.start_frame) {
                last_muzzle_log = shot.start_frame;
                host->log("[riseaim/cam] muzzle frame=%llu dt=%llu aim_yaw_in=%u used_yaw=%u fire_yaw=%u locked=%d\n",
                          (unsigned long long)*present, (unsigned long long)(*present - shot.start_frame),
                          (unsigned)s_yaw, (unsigned)shot.muzzle_yaw, (unsigned)shot.fire_aim_yaw, locked ? 1 : 0);
            }
        }
        (void)s_2ee4;
        if (aimed_walk(p) && !(U32(p + 0x4bc) & 0x2020) && guest_readable(p + 0x2ee4u, 4)) {
            uint32_t saved = U32(p + 0x2ee4u);
            U32(p + 0x2ee4u) = U32(p + AIM_YAW);
            next_hook(c, HBG_MUZZLE_POS);
            U32(p + 0x2ee4u) = saved;
        } else {
            next_hook(c, HBG_MUZZLE_POS);
        }
        if (locked) {
            U32(p + AIM_YAW) = s_yaw;
            U32(p + 0x14b8) = s_b8;
            U32(p + 0x14bc) = s_bc;
            if (guest_readable(p + 0x2ee4u, 4) && shot.fire_2ee4) U32(p + 0x2ee4u) = s_2ee4;
        }
        return;
    }
    if (aimed_walk(p) && !(U32(p + 0x4bc) & 0x2020) && guest_readable(p + 0x2ee4u, 4)) {
        uint32_t saved = U32(p + 0x2ee4u);
        U32(p + 0x2ee4u) = U32(p + AIM_YAW);
        next_hook(c, HBG_MUZZLE_POS);
        U32(p + 0x2ee4u) = saved;
        return;
    }
    next_hook(c, HBG_MUZZLE_POS);
}

typedef struct { uint32_t pc; Hook hook; const char *name; } StrafeHookEntry;
static StrafeHookEntry hooks[11];
static size_t installed;

static DWORD WINAPI install(void *unused) {
    (void)unused;
    unsigned attempts = 0;
    while (WaitForSingleObject(stop_event, 20) == WAIT_TIMEOUT) {
        int r = sym_resolve_guest_once(host ? host->log : NULL);
        if (r == 0) continue;
        if (r < 0) break;

        hooks[0]  = (StrafeHookEntry){SET_ACTION,       set_action,    "riseaim:strafe_stop"};
        hooks[1]  = (StrafeHookEntry){SET_ACTION_VT,    set_action_vt, "riseaim:roll_dir"};
        hooks[2]  = (StrafeHookEntry){AIM_TURN,         aim_turn,      "riseaim:strafe_mode"};
        hooks[3]  = (StrafeHookEntry){STICK_HEADING,    stick_heading, "riseaim:strafe_heading"};
        hooks[4]  = (StrafeHookEntry){ROOT_MOTION,      root_motion,   "riseaim:strafe_motion"};
        hooks[5]  = (StrafeHookEntry){ANIM_MOTION,      anim_motion,   "riseaim:strafe_animation"};
        hooks[6]  = (StrafeHookEntry){CAMERA_STICK,     camera_stick,  "riseaim:strafe_mouse"};
        hooks[7]  = (StrafeHookEntry){AIM_CAMERA,       aim_camera,    "riseaim:strafe_aimcam"};
        hooks[8]  = (StrafeHookEntry){HBG_RETICLE_MODE, reticle_mode,  "riseaim:reticle_mode"};
        hooks[9]  = (StrafeHookEntry){HBG_MUZZLE_POS,   muzzle_pos,    "riseaim:muzzle_pos"};
        hooks[10] = (StrafeHookEntry){HBG_AIM_ACT,      hbg_aim_act,   "riseaim:hbg_aim_act"};

        bool all_dispatched = true;
        for (size_t i = 0; i < sizeof hooks / sizeof hooks[0]; i++) {
            if (!hooks[i].pc || !lookup(hooks[i].pc)) {
                all_dispatched = false;
                if (++attempts == 250) {
                    host->log("[riseaim/strafe] dispatch unavailable: %s port=%s\n",
                              hooks[i].name, sym_effective_port());
                    return 0;
                }
                break;
            }
        }
        if (!all_dispatched) continue;

        install_snap();
        for (; installed < sizeof hooks / sizeof hooks[0]; ++installed) {
            uint32_t addr = register_hook(hooks[installed].name, hooks[installed].hook);
            if (!addr || !set_outer(hooks[installed].pc, addr)) break;
        }
        if (installed == sizeof hooks / sizeof hooks[0]) {
            InterlockedExchange(&ready, 1);
            host->log("[riseaim/strafe] installed aim_strafe=1 port=%s sig=%u/%u table=%u/%u\n",
                      sym_effective_port(),
                      (unsigned)g_riseaim_syms.sig_count, (unsigned)SYM_G_COUNT,
                      (unsigned)g_riseaim_syms.table_count, (unsigned)SYM_G_COUNT);
            return 0;
        }
        host->log("[riseaim/strafe] install failed at %s; rolling back\n", hooks[installed].name);
        while (installed) set_outer(hooks[--installed].pc, 0);
        if (snap_pc) { set_outer(snap_pc, 0); snap_pc = 0; }
        break;
    }
    host->log("[riseaim/strafe] hooks inactive\n");
    return 0;
}

void aim_strafe_start(const MhguHost *h, int enabled) {
    if (!enabled || !h->module_dir || !sym_port_accepted()) return;
    char ini[1024];
    if (snprintf(ini, sizeof ini, "%s\\rise_aim.ini", h->module_dir) >= (int)sizeof ini) return;
    if ((int)GetPrivateProfileIntA("RiseAim", "aim_strafe", 1, ini) < 1) {
        h->log("[riseaim/strafe] aim_strafe=0\n");
        return;
    }
    camera_diagnostics = GetPrivateProfileIntA("RiseAim", "CameraDiagnostics", 0, ini) != 0;
    int degrees = (int)GetPrivateProfileIntA("RiseAim", "aim_snap_cap", 180, ini);
    snap_cap = (degrees <= 0 ? 0 : degrees > 180 ? 180 : degrees) * 182;
    crouch_no_wasd_cam = (int)GetPrivateProfileIntA("RiseAim", "crouch_no_wasd_cam", 1, ini) >= 1 ? 1 : 0;
    HMODULE exe = GetModuleHandleW(NULL);
    lookup = (void *)GetProcAddress(exe, "dispatch_lookup");
    register_hook = (void *)GetProcAddress(exe, "hle_register");
    set_outer = (void *)GetProcAddress(exe, "fnhook_set_outer");
    next_hook = (void *)GetProcAddress(exe, "fnhook_call_next");
    weapon = (void *)GetProcAddress(exe, "input_view_weapon");
    view_context = (void *)GetProcAddress(exe, "input_view_context");
    input_get = (void *)GetProcAddress(exe, "input_get");
    present = (void *)GetProcAddress(exe, "g_present_count");
    if (!lookup || !register_hook || !set_outer || !next_hook || !weapon || !input_get || !present) return;
    if (!view_context) snap_cap = 0;
    host = h;
    if (!bind_mouse_queue(exe)) host->log("[riseaim/aimstop] unsupported mousecam build\n");
    stop_event = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (stop_event) loader = CreateThread(NULL, 0, install, NULL, 0, NULL);
}

void aim_strafe_bind_mouse_readonly(void) {
    if (!image)
        bind_mouse_queue(GetModuleHandleW(NULL));
}

bool aim_strafe_pending_counts(float *out) {
    if (!g_riseaim_mousecam.bound || !out) return false;
    *out = RAW_X + TRAIL_X;
    return true;
}

uint32_t aim_strafe_cached_cam(void) {
    if (last_cam) return last_cam;
    return g_riseaim_mousecam.cam_ptr ? *g_riseaim_mousecam.cam_ptr : 0;
}

int aim_strafe_is_active(void) {
    return InterlockedCompareExchange(&ready, 0, 0) != 0;
}

uint32_t aim_strafe_snap_pc(void) {
    return snap_pc;
}

void aim_strafe_stop(void) {
    if (!stop_event) return;
    SetEvent(stop_event);
    if (loader) {
        WaitForSingleObject(loader, INFINITE);
        CloseHandle(loader);
    }
    InterlockedExchange(&ready, 0);
    if (snap_pc) set_outer(snap_pc, 0);
    while (installed) set_outer(hooks[--installed].pc, 0);
    CloseHandle(stop_event);
}
