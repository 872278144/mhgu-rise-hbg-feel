/* Pure controller and movement rules. The Switch input word here is the
 * gameplay translator's input ("ew" in MHGURecomp's runtime/actions.c).
 * Menu input uses a separate translator which we leave alone. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    EW_MINUS = 1, EW_L3 = 2, EW_R3 = 4, EW_PLUS = 8,
    EW_UP = 0x10, EW_RIGHT = 0x20, EW_DOWN = 0x40, EW_LEFT = 0x80,
    EW_L = 0x100, EW_R = 0x200, EW_ZL = 0x400, EW_ZR = 0x800,
    EW_X = 0x1000, EW_A = 0x2000, EW_B = 0x4000, EW_Y = 0x8000,
    MB_R = 0x40, MB_ZR = 0x800, MB_WEAPON_R = 0x8000
};

typedef struct {
    bool enabled, controls, strafe, draw, reload, crouch, roll;
    bool swap_triggers, swap_face;
} Options;

#define DEFAULT_OPTIONS {true, true, true, true, true, true, true, false, false}

typedef struct {
    bool drawn, empty, siege, selecting, bar, restricted, dash_zr;
} Hunter;

typedef struct {
    bool aim, draw_or_reload, siege_edge, sheathe_edge, wait_release;
} PadState;

static inline bool siege_action(uint16_t st, uint16_t id) {
    if (st != 0x10) return false;
    return id == 0x59 || id == 0x5b || id == 0x62 || id == 0x1a ||
           id == 0x1c || id == 0x63 || id == 0x64 || id == 0x1d ||
           id == 0x1e || id == 0x21;
}

/* Siege selection can start before the bar flag becomes visible. */
static inline bool selecting_action(uint16_t st, uint16_t id) {
    if (st != 0x10) return false;
    return id == 0x1a || id == 0x22 || (id >= 0x25 && id <= 0x29) ||
           id == 0x2c || id == 0x34 || id == 0x39 || id == 0x59 ||
           id == 0x5b || id == 0x5d || id == 0x5e;
}

static inline bool aimed_shot(uint32_t st, uint32_t id) {
    return (st == 1 && (id == 0x2e || id == 0x2f)) ||
           (st == 0x10 && (id == 5 || id == 0x7c));
}

/* A press starting in another context must not become a new shot,
 * sheathe or siege command on the frame we return to the hunt. */
static inline void pause_pad(uint32_t in, Options cfg, PadState *s) {
    *s = (PadState){
        .wait_release = (in & (cfg.swap_triggers ? EW_ZL : EW_ZR)) != 0,
        .siege_edge = (in & EW_A) != 0, .sheathe_edge = (in & EW_R) != 0
    };
}

static inline uint32_t remap(uint32_t in, Hunter h, Options cfg, PadState *s) {
    if (!cfg.enabled || !cfg.controls || h.selecting || h.restricted ||
        h.bar || (in & (EW_L | EW_PLUS | EW_MINUS))) {
        pause_pad(in, cfg, s);
        return in;
    }
    uint32_t aim_key = cfg.swap_triggers ? EW_ZR : EW_ZL;
    uint32_t fire_key = cfg.swap_triggers ? EW_ZL : EW_ZR;
    bool fire = (in & fire_key) != 0;
    if (!fire) s->wait_release=false;
    if (s->wait_release) fire=false;
    bool east = (in & EW_A) != 0;
    bool run = (in & EW_R) != 0;
    uint32_t out = in & ~(EW_R | EW_ZR | EW_ZL);
    if (cfg.swap_face) {
        out &= ~(EW_X | EW_Y);
        if (in & EW_X) out |= EW_Y;
        if (in & EW_Y) out |= EW_X;
    }
    /* Do not let RT change from draw/reload into a shot while still held. */
    if (!fire) s->draw_or_reload = false;
    else if ((!h.drawn && cfg.draw) || (h.drawn && h.empty && cfg.reload && !h.siege))
        s->draw_or_reload = true;
    s->aim = h.drawn && (in & aim_key) && !s->draw_or_reload;
    if (!h.drawn) {
        if (run) out |= h.dash_zr ? EW_ZR : EW_R;
        if (fire && cfg.draw) out = (out & ~EW_A) | EW_X;
    } else {
        if (s->aim) out |= h.dash_zr ? EW_ZR : EW_R;
        if (run && !s->sheathe_edge && !fire && !s->aim &&
            !(in & (EW_A | EW_B | EW_X | EW_Y))) out |= EW_Y;
        if (cfg.crouch && east) {
            out &= ~EW_A;
            if (!s->siege_edge && !fire) out |= h.siege ? EW_B : (EW_X | EW_A);
        }
        if (fire) {
            if (s->draw_or_reload) {
                out &= ~EW_A;
                if (cfg.reload && h.empty && !h.siege) out |= EW_X;
            } else out |= EW_A;
        }
    }
    s->siege_edge = east;
    s->sheathe_edge = run;
    return out;
}

/* Player angles are unsigned 16-bit turns. Keep this library freestanding
 * for both the ARM interpreter and emulators. */
static inline float abs_f(float a) { return a < 0.f ? -a : a; }
static inline bool direction(float x, float y, uint16_t *angle) {
    if (!(x >= -1.01f && x <= 1.01f && y >= -1.01f && y <= 1.01f)) return false;
    float ax = abs_f(x), ay = abs_f(y);
    if (ax*ax + ay*ay < .0144f) return false;
    float t = ax > ay ? ay/ax : ax/ay;
    /* atan(t) on [0,1], by reducing to [-tan(pi/8),tan(pi/8)]. */
    bool diagonal = t > .41421356f;
    if (diagonal) t = (t-1.f) / (t+1.f);
    float q = t*t;
    float a = t*(1.f-q*(1.f/3.f-q*(1.f/5.f-q*(1.f/7.f-q*(1.f/9.f-q/11.f)))));
    float u = a * 10430.37835f + (diagonal ? 8192.f : 0.f);
    if (ax > ay) u = 16384.f-u;
    if (y < 0) u = 32768.f-u;
    int n = (int)(u+.5f);
    *angle = (uint16_t)(x > 0 ? -n : n);
    return true;
}

static inline float sin_turn(uint16_t angle) {
    unsigned t = angle & 0x7fffu;
    if (t > 0x4000u) t = 0x8000u-t;
    float a = (float)t * .00009587379924f;
    float s = a*a;
    float v = a*(1.f-s*(1.f/6.f-s*(1.f/120.f-s*(1.f/5040.f-s*(1.f/362880.f-s/39916800.f)))));
    return angle & 0x8000u ? -v : v;
}

static inline void turn_delta(float x, float z, uint16_t angle, float *out_x, float *out_z) {
    float sn = sin_turn(angle), cs = sin_turn((uint16_t)(angle+0x4000u));
    *out_x = cs*x+sn*z;
    *out_z = cs*z-sn*x;
}
