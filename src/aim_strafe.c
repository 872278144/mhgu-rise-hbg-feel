// MHGURecomp 0.20.3, HBG aimed walk. Guest angles are one turn per 65536.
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

#define STICK_HEADING 0x47f678u
#define AIM_TURN      0x4a1738u
#define CAMERA_STICK  0x2255ccu
#define SET_ACTION    0x4831e0u
#define SET_ACTION_VT 0x4ab670u
#define ROOT_MOTION   0x73a5bcu
#define ANIM_MOTION   0xb54a68u
#define BODY_YAW         0xfecu
#define AIM_YAW          0x14a0u
#define BODY_TURN        0x4807a0u
#define BODY_STORE       0x480898u
#define AIM_CAMERA       0x226e84u
#define HBG_RETICLE_MODE 0x138bb1cu
#define HBG_MUZZLE_POS   0x13891fcu
#define HBG_AIM_ACT      0x138b238u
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

static bool guest_readable(uint32_t a, size_t n) {
    MEMORY_BASIC_INFORMATION m;
    return VirtualQuery((const void *)GUEST(a), &m, sizeof m) &&
           m.State == MEM_COMMIT &&
           !(m.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
           GUEST(a) + n <= (uintptr_t)m.BaseAddress + m.RegionSize;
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

// The 0.20.3 mousecam exporter only provides add(), not drain(). These data
// and mutex RVAs belong to the exact CodeView build below.
static unsigned char *image;
#define HOST_VALUE(type, rva) (*(type *)(image + (rva)))
#define RAW_X       HOST_VALUE(float, 0xdba490)
#define RAW_Y       HOST_VALUE(float, 0xdba494)
#define TRAIL_X     HOST_VALUE(float, 0xdba4b8)
#define TRAIL_Y     HOST_VALUE(float, 0xdba4b4)
#define REST_YAW    HOST_VALUE(float, 0xdba4bc)
#define REST_PITCH  HOST_VALUE(float, 0xdba4b0)
#define STICK_RUNS  HOST_VALUE(uint32_t, 0xdba4a8)
#define LAST_RUNS   HOST_VALUE(uint32_t, 0xdba4c0)
#define MOUSE_MUTEX (image + 0x95e8c8)

// mhgurecomp 0.20.3 internals (static, verified by prologue bytes in bind_mouse_queue).
typedef bool (*HostTakeTurn)(uint32_t inv, int32_t *dyaw, int32_t *dpitch);
typedef int (*HostAimPitchTurn)(void *cpu, uint32_t cam, uint32_t player, uint32_t mode, int32_t dpitch);
static HostTakeTurn host_take_turn;
static HostAimPitchTurn host_aim_pitch_turn;
static uint64_t last_turn_present;

static uint32_t resolve_cam(uint32_t p) {
    if (strafe_valid_cam_for(last_cam, p)) return last_cam;
    if (image) {
        uint32_t cand = HOST_VALUE(uint32_t, 0xdba498);
        if (strafe_valid_cam_for(cand, p)) {
            last_cam = cand;
            return cand;
        }
    }
    return 0;
}

enum SnapGate { GATE_CONTEXT, GATE_PLAYER, GATE_WEAPON, GATE_DRAWN, GATE_MASK, GATE_AIM, GATE_OK };
static void snap_skip(enum SnapGate gate, const char *ctx) {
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
    if (p < 0x08000000u || p > 0xf0000000u - 0x2510u || (p & 3)) {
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
        if (!snap.last_ambiguous || now - snap.last_ambiguous >= 1000) {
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
    if (!snap.last_log || now - snap.last_log >= 1000) {
        host->log("[riseaim/aimsnap] diff=%d step=%d frame=%llu ctx=%s\n", diff, step,
                  (unsigned long long)frame, ctx);
        snap.last_log = now;
    }
}

static void snap_entry(Cpu *c) {
    uint32_t p = c->r[0];
    snap_at(p, &U32(p + BODY_YAW));
    next_hook(c, BODY_TURN);
    if (p >= 0x08000000u && p <= 0xf0000000u - 0x2510u && !(p & 3) && (U8(p + 0x13cc) & 1)) {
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

static _Thread_local struct {
    uint32_t player;
    uint64_t mode_frame;
} yaw;
static _Thread_local uint32_t stopped_player;

static bool bind_mouse_queue(HMODULE exe) {
    static const unsigned char build[] = {
        'R','S','D','S',0xb7,0x4a,0x69,0x48,0x22,0x67,0x63,0xb7,
        0x4c,0x4c,0x44,0x20,0x50,0x44,0x42,0x2e,1,0,0,0
    };
    unsigned char *base = (unsigned char *)exe;
    IMAGE_NT_HEADERS *nt = (void *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x6b07468d || nt->OptionalHeader.SizeOfImage != 0x2a28000 ||
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG].VirtualAddress != 0x95b000 ||
        (void *)GetProcAddress(exe, "mousecam_add") != base + 0xeff20 ||
        memcmp(base + 0x95b01c, build, sizeof build)) return false;
    if (!GetProcAddress(exe, "config_live_mouse_sensitivity")) return false;
    image = base;
    // Post-shot camera (v1.1.2): reuse the host's own mouse math so look speed,
    // smoothing and Y-invert stay identical to the normal aimed camera.
    static const unsigned char take_turn_head[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57};
    static const unsigned char pitch_turn_head[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xec, 0x30};
    if (!memcmp(base + 0xf05d0, take_turn_head, sizeof take_turn_head))
        host_take_turn = (HostTakeTurn)(void *)(base + 0xf05d0);
    if (!memcmp(base + 0xf0850, pitch_turn_head, sizeof pitch_turn_head))
        host_aim_pitch_turn = (HostAimPitchTurn)(void *)(base + 0xf0850);
    return true;
}

static bool holding_aim(uint32_t p) {
    return InterlockedCompareExchange(&ready, 0, 0) && p >= 0x08000000u &&
           p < 0xf0000000u && !(p & 3) && (U8(p + 0x13cc) & 1) &&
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
#define RSTICK_YAW_DEG_PER_S 150.0f
#define RSTICK_PITCH_DEG_PER_S 90.0f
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
static bool crouch_rstick_active;
static float dt_override;  // unit tests only

static uint8_t read_guest_cam_invert(void) {
    if (!guest_readable(0x1a8ca48u, 4)) return 0;
    uint32_t gc = U32(0x1a8ca48u);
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
static void rstick_turn(float nx, float ny, uint8_t inv, float dt, int32_t *dyaw, int32_t *dpitch) {
    float yaw = -nx * RSTICK_YAW_DEG_PER_S * UNITS_PER_DEG * dt;  // guest: turning right lowers yaw
    float pit = ny * RSTICK_PITCH_DEG_PER_S * UNITS_PER_DEG * dt;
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
            if (host && host->log)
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
            LAST_RUNS = STICK_RUNS;
        } else {
            mdyaw = mdpitch = 0;
        }
    }
    int32_t sdyaw = 0, sdpitch = 0, rx = 0, ry = 0;
    float nx = 0, ny = 0;
    float dt = guest_dt_seconds(p);
    if (read_rstick(&rx, &ry, &nx, &ny)) rstick_turn(nx, ny, inv, dt, &sdyaw, &sdpitch);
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
    if (!shot.logged && (dyaw || dpitch) && host && host->log) {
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
        if (abs(worst) > 2000) {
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
    if (host && host->log) {
        host->log("[riseaim/crouchsnap] act=%x:%02x yaw_before=%u yaw_after=%u cam_look=%u diff=%d frame=%llu\n",
                  (unsigned)U16(p + 0x2506), (unsigned)U16(p + 0x250a),
                  (unsigned)yaw_before, (unsigned)cam_look, (unsigned)cam_look,
                  diff, (unsigned long long)frame);
    }
}

static void camera_stick(Cpu *c) {
    uint32_t cam = c->r[0];
    if (!image || cam < 0x08000000u || cam >= 0xf0000000u || (cam & 3)) {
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
        uint16_t yaw0 = crouch_free ? U16(cam + 0x9e4) : 0, pit0 = crouch_free ? U16(cam + 0x9e8) : 0;
        next_hook(c, CAMERA_STICK);
        if (crouch_free) {
            // v1.1.2: the native free camera only reads the right stick past ~49%
            // (digital thresholds). Add the proportional part when it did not move.
            int32_t rx = 0, ry = 0, dyaw = 0, dpitch = 0;
            float nx = 0.0f, ny = 0.0f;
            if (read_rstick(&rx, &ry, &nx, &ny)) {
                bool native = U16(cam + 0x9e4) != yaw0 || U16(cam + 0x9e8) != pit0;
                if (!native) {
                    rstick_turn(nx, ny, read_guest_cam_invert(), guest_dt_seconds(p), &dyaw, &dpitch);
                    if (dyaw) {
                        U32(cam + 0x9ec) = (uint16_t)(U16(cam + 0x9ec) + dyaw);
                        U32(cam + 0x9e4) = (uint16_t)(U16(cam + 0x9e4) + dyaw);
                    }
                    if (dpitch) {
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
                uint64_t now = GetTickCount64();
                if (host && host->log && (!crouch_rstick_active || now - last_rstick_log_ms >= 250)) {
                    host->log("[riseaim/crouchcam] rstick=(%d,%d) applied=1 src=%s dyaw=%d dpitch=%d frame=%llu\n",
                              (int)rx, (int)ry, native ? "native" : "proportional", (int)dyaw, (int)dpitch,
                              (unsigned long long)*present);
                    last_rstick_log_ms = now;
                }
                crouch_rstick_active = true;
            } else if (crouch_rstick_active) {
                crouch_rstick_active = false;
                if (host && host->log)
                    host->log("[riseaim/crouchcam] rstick=(0,0) applied=0 frame=%llu\n", (unsigned long long)*present);
            }
        }
        if (riseaim_session_enabled) riseaim_session_add_mouse_dx(*present, rx0 - RAW_X);
        if (valid_player(p)) {
            dpad_cam_observe(p, cam);
            if (riseaim_session_enabled) riseaim_session_sample(p, cam);
            else if (riseaim_jump_enabled) riseaim_jump_sample(p, cam);
        }
        return;
    }
    if (riseaim_session_enabled) riseaim_session_add_mouse_dx(*present, RAW_X);
    uint16_t cam_before = U16(cam + 0x9e4);
    uint16_t aim_before = U16(p + AIM_YAW);
    uint16_t eye_before = U16(cam + 0x9dc);
    next_hook(c, CAMERA_STICK);
    int16_t dcam = (int16_t)(U16(cam + 0x9e4) - cam_before);
    int16_t daim = (int16_t)(U16(p + AIM_YAW) - aim_before);
    int16_t deye = (int16_t)(U16(cam + 0x9dc) - eye_before);
    bool raising = U16(p + 0x2506) == 1 && U16(p + 0x250a) == 0x2d;
    if (aimed_walk(p) || (raising && snap_cap > 0)) {
        uint16_t want_aim = (uint16_t)(aim_before + dcam);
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
    if (valid_player(p) && holding_aim(p))
        snap_at(p, &U32(p + BODY_YAW));
    if (aimed_walk(p)) {
        yaw.player = c->r[1] == 0 ? p : 0;
        yaw.mode_frame = *present;
        uint32_t cam = resolve_cam(p);
        uint16_t aim_before = U16(p + AIM_YAW);
        float rx0 = (riseaim_session_enabled && image) ? RAW_X : 0.0f;
        next_hook(c, AIM_TURN);
        if (riseaim_session_enabled && image) riseaim_session_add_mouse_dx(*present, rx0 - RAW_X);
        int16_t daim = (int16_t)(U16(p + AIM_YAW) - aim_before);
        if (daim && cam) {
            U32(cam + 0x9e4) = (uint16_t)(U16(cam + 0x9e4) + daim);
            U32(cam + 0x9ec) = (uint16_t)(U16(cam + 0x9ec) + daim);
        }
        return;
    }
    if (yaw.player == p) yaw.player = 0;
    if (is_crouch_fire(p)) {
        // Crouch fire (Siege Mode): the left stick / WASD must not turn the aim,
        // but the right stick must (v1.1.2). Neutralize everything the driver
        // computed from the left stick and substitute the right stick only;
        // mousecam's post-hook turn is untouched.
        uint32_t yaw_before = U16(p + AIM_YAW);
        int32_t rx = 0, ry = 0, dyaw = 0, dpitch = 0;
        float nx = 0.0f, ny = 0.0f, dpitch_deg = 0.0f;
        bool rs = read_rstick(&rx, &ry, &nx, &ny);
        if (rs) {
            rstick_turn(nx, ny, read_guest_cam_invert(), guest_dt_seconds(p), &dyaw, &dpitch);
            dpitch_deg = (float)dpitch / UNITS_PER_DEG;
            c->r[2] = (uint16_t)(yaw_before + dyaw);
            c->r[3] = 1u;
            c->v.f[0] = dpitch_deg * 2.0f;
        } else {
            c->r[2] = yaw_before;
            c->r[3] = 0;
            c->v.f[0] = 0.0f;
        }
        uint64_t now = GetTickCount64();
        if (host && host->log && present &&
            ((rs && (!crouch_rstick_active || now - last_rstick_log_ms >= 250)) ||
             (!rs && crouch_rstick_active))) {
            host->log("[riseaim/crouchcam] rstick=(%d,%d) applied=%d dyaw=%d dpitch=%.3f yaw=%u frame=%llu\n",
                      (int)rx, (int)ry, rs ? 1 : 0, (int)dyaw, (double)dpitch_deg,
                      (unsigned)yaw_before, (unsigned long long)*present);
            last_rstick_log_ms = now;
        }
        crouch_rstick_active = rs;
    }
    if (image && valid_player(p) && holding_aim(p) && last_stick_present < *present) {
        // camera_stick did not run this present (e.g. just stopped from 2:16 to 1:46);
        // keep mhgurecomp's aim_turn from skipping one frame and surging on the next.
        LAST_RUNS = STICK_RUNS;
    }
    float rx0 = (riseaim_session_enabled && image) ? RAW_X : 0.0f;
    // v1.1.2: while the bullet has not left the barrel the native turn (mouse and
    // right stick) moves the view, but the aim yaw/pitch the bullet reads stays at
    // the firing-instant reticle; the difference is replayed after the spawn.
    uint32_t cam_h = resolve_cam(p);
    uint16_t hold_st = valid_player(p) ? U16(p + 0x2506) : 0, hold_no = valid_player(p) ? U16(p + 0x250a) : 0;
    bool hold = valid_player(p) && shot.active && shot.pending_spawn && shot.player == p &&
                is_shot_recoil_act(hold_st, hold_no);
    uint16_t y0 = hold ? U16(p + AIM_YAW) : 0;
    float p0 = hold ? F32(p + 0x14b8u) : 0.0f, p1 = hold ? F32(p + 0x14bcu) : 0.0f;
    uint16_t cam0 = (valid_player(p) && cam_h) ? U16(cam_h + 0x9dc) : 0;
    next_hook(c, AIM_TURN);
    if (riseaim_session_enabled && image) riseaim_session_add_mouse_dx(*present, rx0 - RAW_X);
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
        if (dcam && !shot.logged && host && host->log) {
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
        cam_monitor(p, cam);
        dpad_cam_observe(p, cam);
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
        LAST_RUNS = STICK_RUNS;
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
    if (!aimed_walk(p)) return false;
    if (yaw.mode_frame == *present && yaw.player == 0) return false;
    int32_t stick[4];
    uint64_t buttons;
    input_get(&buttons, stick); // effective remapped movement, Y positive forward
    if (!stick[0] && !stick[1]) return false;
    int offset = (int)lround(atan2(-(double)stick[0], stick[1]) * (65536.0 / 6.283185307179586));
    *basis = (uint16_t)(U32(p + AIM_YAW) + offset);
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
    if (p >= 0x08000000u && p <= 0xf0000000u - 0x2510u && !(p & 3) && (U8(p + 0x13cc) & 1)) {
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
        if (host && host->log && present && shot.first_input_frame) {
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

static const struct { uint32_t pc; Hook hook; const char *name; } hooks[] = {
    {SET_ACTION, set_action, "riseaim:strafe_stop"},
    {SET_ACTION_VT, set_action_vt, "riseaim:roll_dir"},
    {AIM_TURN, aim_turn, "riseaim:strafe_mode"},
    {STICK_HEADING, stick_heading, "riseaim:strafe_heading"},
    {ROOT_MOTION, root_motion, "riseaim:strafe_motion"},
    {ANIM_MOTION, anim_motion, "riseaim:strafe_animation"},
    {CAMERA_STICK, camera_stick, "riseaim:strafe_mouse"},
    {AIM_CAMERA, aim_camera, "riseaim:strafe_aimcam"},
    {HBG_RETICLE_MODE, reticle_mode, "riseaim:reticle_mode"},
    {HBG_MUZZLE_POS, muzzle_pos, "riseaim:muzzle_pos"},
    {HBG_AIM_ACT, hbg_aim_act, "riseaim:hbg_aim_act"},
};
static size_t installed;

static DWORD WINAPI install(void *unused) {
    (void)unused;
    while (WaitForSingleObject(stop_event, 20) == WAIT_TIMEOUT) {
        if (!lookup(ROOT_MOTION) || !lookup(AIM_TURN) || !lookup(STICK_HEADING) ||
            !lookup(ANIM_MOTION) || !lookup(SET_ACTION) || !lookup(SET_ACTION_VT) ||
            !lookup(CAMERA_STICK) || !lookup(AIM_CAMERA) || !lookup(HBG_RETICLE_MODE) ||
            !lookup(HBG_MUZZLE_POS) || !lookup(HBG_AIM_ACT)) continue;
        // Dispatch tables are loaded before the guest text. Wait for its
        // mapping before comparing the exact instructions on this build.
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((void *)GUEST(0x73a6f8), &mbi, sizeof mbi) ||
            mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) continue;
        if (!U32(0x73a6f8) || !guest_readable(SET_ACTION_VT, 8) ||
            !guest_readable(HBG_RETICLE_MODE, 16) || !guest_readable(HBG_MUZZLE_POS, 8) ||
            !guest_readable(HBG_AIM_ACT, 16)) continue;
        if (U32(0x4e5bc4) != 0xe3a02030 || U32(0x4e5bd8) != 0xeafe7580 ||
            U32(0x73a6f8) != 0xe19400b5 || U32(0x480898) != 0xe5801000 ||
            U32(0x47f718) != 0xe7840001 || U32(0x4a1794) != 0x07842000 ||
            U32(0xb55aa0) != 0xed882a10 || U32(0xb55aa8) != 0xed881a12 ||
            U32(0x226e84) != 0xe92d48f0 || U32(0x226e88) != 0xed2d8b10 ||
            U32(0x4ab670) != 0xe92d47f0 || U32(0x4ab674) != 0xe24dd018 ||
            U32(0x138bb1c) != 0xe92d4830 || U32(0x138bb20) != 0xe1a05000 ||
            U32(0x138bb24) != 0xebc45825 || U32(0x138bb28) != 0xe3a04001 ||
            U32(0x13891fc) != 0xe92d4ff0 || U32(0x1389200) != 0xe24dd004 ||
            U32(0x138b238) != 0xe92d4070 || U32(0x138b23c) != 0xe24dd008 ||
            U32(0x138b240) != 0xe1a04000 || U32(0x138b244) != 0xe1a05001) break;
        install_snap();
        for (; installed < sizeof hooks / sizeof hooks[0]; ++installed) {
            uint32_t addr = register_hook(hooks[installed].name, hooks[installed].hook);
            if (!addr || !set_outer(hooks[installed].pc, addr)) break;
        }
        if (installed == sizeof hooks / sizeof hooks[0]) {
            InterlockedExchange(&ready, 1);
            host->log("[riseaim/strafe] installed aim_strafe=1\n");
            return 0;
        }
        break;
    }
    host->log("[riseaim/strafe] hooks inactive\n");
    return 0;
}

void aim_strafe_start(const MhguHost *h, int enabled) {
    if (!enabled || !h->module_dir || !h->port_version || strcmp(h->port_version, "0.20.3")) return;
    char ini[1024];
    if (snprintf(ini, sizeof ini, "%s\\rise_aim.ini", h->module_dir) >= (int)sizeof ini) return;
    if ((int)GetPrivateProfileIntA("RiseAim", "aim_strafe", 1, ini) < 1) {
        h->log("[riseaim/strafe] aim_strafe=0\n");
        return;
    }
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
    if (!image || !out) return false;
    *out = RAW_X + TRAIL_X;
    return true;
}

uint32_t aim_strafe_cached_cam(void) {
    if (last_cam) return last_cam;
    return image ? HOST_VALUE(uint32_t, 0xdba498) : 0;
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
