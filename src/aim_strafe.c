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
        next_hook(c, CAMERA_STICK);
        if (riseaim_session_enabled) riseaim_session_add_mouse_dx(*present, rx0 - RAW_X);
        if (valid_player(p)) {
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
    return (st == 2 && (no == 16 || no == 0)) ||
           (st == 1 && (no == 0 || no == 0x2d || no == 0x2e || no == 0x2f)) ||
           (st == 0x10 && (no == 5 || no == 0x7c));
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
        // Neutralize left-stick (WASD) yaw/pitch passed into AIM_TURN during
        // HBG crouch fire (Siege Mode) while preserving mousecam's post-hook turn.
        c->r[2] = U32(p + AIM_YAW);
        c->r[3] = 0;
        c->v.f[0] = 0.0f;
    }
    if (image && valid_player(p) && holding_aim(p) && last_stick_present < *present) {
        // camera_stick did not run this present (e.g. just stopped from 2:16 to 1:46);
        // keep mhgurecomp's aim_turn from skipping one frame and surging on the next.
        LAST_RUNS = STICK_RUNS;
    }
    float rx0 = (riseaim_session_enabled && image) ? RAW_X : 0.0f;
    next_hook(c, AIM_TURN);
    if (riseaim_session_enabled && image) riseaim_session_add_mouse_dx(*present, rx0 - RAW_X);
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
    next_hook(c, AIM_CAMERA);
    if (rolling) {
        U32(cam + 0x9e4) = roll_e4;
        U32(cam + 0x9ec) = roll_ec;
        U32(cam + 0x9dc) = roll_dc;
    } else if (valid_player(p) && holding_aim(p) && strafe_valid_cam_for(cam, p) && !(U32(p + 0x4bc) & 0x2020)) {
        uint16_t st = U16(p + 0x2506), no = U16(p + 0x250a);
        bool raising = st == 1 && no == 0x2d;
        bool in_aim_act = aimed_walk(p) || raising || is_aim_shot_act(st, no);
        if (in_aim_act) {
            if (raising && snap_cap <= 0) {
                uint16_t look = (uint16_t)(U16(cam + 0x9dc) ^ 0x8000u);
                U32(p + AIM_YAW) = look;
                U32(cam + 0x9ec) = U16(cam + 0x9dc);
            } else {
                uint16_t want_back = (uint16_t)(U16(p + AIM_YAW) ^ 0x8000u);
                if (U16(cam + 0x9e4) != want_back) U32(cam + 0x9e4) = want_back;
                if (U16(cam + 0x9ec) != want_back) U32(cam + 0x9ec) = want_back;
                if (U16(cam + 0x9dc) != want_back) U32(cam + 0x9dc) = want_back;
            }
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
    if (p == stopped_player) stopped_player = 0;
    // The zero-stick branch at 4e5bc4 requests 1:30 (hex), leaving aim.
    // Re-enter the stationary aimed action used before the first strafe.
    // Preserve aim_pitch (+0x14B8/+0x14BC) and +0x638 because 4ab760/73a45c
    // reset them to 0 on 1:0x2e entry while eye_pitch stays tilted.
    bool preserve_pitch = false;
    float saved_pitch = 0.0f, saved_pitch2 = 0.0f, saved_blend = 0.0f;
    if (c->r[1] == 1 && c->r[2] == 0x30 && c->r[3] == 1 && aimed_walk(p)) {
        int32_t sticks[4];
        uint64_t buttons;
        input_get(&buttons, sticks);
        if (!sticks[0] && !sticks[1]) {
            c->r[2] = 0x2e;
            c->r[3] = 0;
            stopped_player = p;
            preserve_pitch = true;
            saved_pitch = F32(p + 0x14b8u);
            saved_pitch2 = F32(p + 0x14bcu);
            saved_blend = F32(p + 0x638u);
        }
    }
    next_hook(c, SET_ACTION);
    if (preserve_pitch) {
        F32(p + 0x14b8u) = saved_pitch;
        F32(p + 0x14bcu) = saved_pitch2;
        F32(p + 0x638u) = saved_blend;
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
