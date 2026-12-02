// act_sample detour (ticket 2026-11-28-14, extended for gamepad in ticket 54).
//
// mhgurecomp.exe 0.20.3: act_sample starts with 16 bytes of position
// independent prologue (push r15..rbx; sub rsp,0x68) on a 16-byte aligned
// address.  We replace those 16 bytes in ONE atomic cmpxchg16b with
// `jmp [rip+0]; <abs64>; nop; nop`, and run the original through a trampoline
// (the same 16 bytes + `jmp [rip+0]; <target+16>`).  The wrapper calls the
// original, optionally notifies a sample callback (which may inject AttackX and
// open a window on frame 0), then clears the configured strip_mask from the
// snapshot while our window is open.
//
// Any mismatch (symbol, bytes, alignment, VirtualProtect...) => no patch.
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "act_hook.h"
#include "sym_resolve.h"

extern void riseaim_log(const char *fmt, ...);

int acthook_filter_ex(uint64_t *hold, uint64_t *pulse, int nvars,
                      uint64_t frame, uint64_t from, uint64_t until,
                      uint64_t strip_mask) {
    int changed = 0;
    if (!hold || !pulse || !strip_mask || !(frame >= from && frame < until)) return 0;
    for (int v = 0; v < nvars; v++) {
        if (!(hold[v] >> ACTHOOK_ATTACK_X & 1)) continue;
        if ((hold[v] | pulse[v]) & strip_mask) changed++;
        hold[v] &= ~strip_mask;
        pulse[v] &= ~strip_mask;
    }
    return changed;
}

int acthook_filter(uint64_t *hold, uint64_t *pulse, int nvars,
                   uint64_t frame, uint64_t from, uint64_t until) {
    return acthook_filter_ex(hold, pulse, nvars, frame, from, until,
                             ACTHOOK_STRIP_ATTACK_A);
}

#if defined(_WIN64)

typedef struct { uint64_t hold[ACTHOOK_VARS]; uint64_t pulse[ACTHOOK_VARS]; } SnapHead;
typedef void (*fn_act_sample)(const void *host, SnapHead *out);

static volatile uint64_t *g_frame;
static volatile uint64_t g_from, g_until;
static volatile uint64_t g_strip_mask = ACTHOOK_STRIP_ATTACK_A;
static volatile LONG64 g_suppressed;
static ActHookSampleCb volatile g_sample_cb;
static fn_act_sample g_trampoline;
static SymX64Detour g_act_detour;
static volatile LONG g_installed;

void acthook_window_ex(uint64_t from, uint64_t until, uint64_t strip_mask) {
    g_strip_mask = strip_mask ? strip_mask : ACTHOOK_STRIP_ATTACK_A;
    g_from = from;
    g_until = until;
}

void acthook_window(uint64_t from, uint64_t until) {
    acthook_window_ex(from, until, ACTHOOK_STRIP_ATTACK_A);
}

uint64_t acthook_suppressed_count(void) { return (uint64_t)g_suppressed; }
int acthook_installed(void) { return g_installed; }
void acthook_set_sample_cb(ActHookSampleCb cb) { g_sample_cb = cb; }

static void hooked_act_sample(const void *host, SnapHead *out) {
    g_trampoline(host, out);
    uint64_t frame = g_frame ? *g_frame : (host ? ((const ActHookHost *)host)->frame : 0);
    ActHookSampleCb cb = g_sample_cb;
    if (cb && host) {
        cb((const ActHookHost *)host, out->hold, out->pulse, ACTHOOK_VARS, frame);
    }
    uint64_t until = g_until;
    if (until && g_frame) {
        int n = acthook_filter_ex(out->hold, out->pulse, ACTHOOK_VARS,
                                  frame, g_from, until, g_strip_mask);
        if (n) InterlockedAdd64(&g_suppressed, n);
    }
}

int acthook_install(volatile uint64_t *present_count) {
    if (g_installed) return 1;
    HMODULE exe = GetModuleHandleA(NULL);
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "act_sample");
    if (!target || !present_count) { riseaim_log("[acthook] skip: no act_sample/g_present_count"); return 0; }

    g_frame = present_count;
    g_until = 0;
    g_strip_mask = ACTHOOK_STRIP_ATTACK_A;
    if (!sym_install_x64_detour("act_sample", target, (const void *)hooked_act_sample,
                                14, &g_act_detour, riseaim_log)) {
        riseaim_log("[acthook] skip: act_sample detour failed");
        return 0;
    }
    g_trampoline = (fn_act_sample)g_act_detour.trampoline;
    g_installed = 1;
    riseaim_log("[acthook] installed act_sample=%p trampoline=%p", (void *)target, g_act_detour.trampoline);
    return 1;
}

void acthook_remove(void) {
    if (!g_installed) return;
    g_sample_cb = NULL;
    g_until = 0;
    sym_remove_x64_detour(&g_act_detour, riseaim_log);
    g_installed = 0;
    Sleep(50);   // let a call already inside the wrapper return before the DLL goes
    riseaim_log("[acthook] removed draw_filter_frames=%llu (suppressed_total=%llu)",
                (unsigned long long)g_suppressed, (unsigned long long)g_suppressed);
}

/* ---- input_set detour for gamepad slow-walk scaling ---- */
typedef void (*fn_input_set)(uint64_t buttons, int32_t lx, int32_t ly, int32_t rx, int32_t ry);
static fn_input_set g_input_set_trampoline;
static SymX64Detour g_input_set_detour;
static volatile LONG g_input_set_installed;
static volatile LONG g_pad_walk_active;
static volatile LONG64 g_pad_walk_frame;
static char g_pad_walk_btn[24];
static uint64_t g_pad_walk_last_log_ms;

void acthook_set_pad_walk(int active, const char *btn_label, uint64_t frame) {
    if (active && btn_label && btn_label[0]) {
        snprintf(g_pad_walk_btn, sizeof g_pad_walk_btn, "%s", btn_label);
    }
    InterlockedExchange64(&g_pad_walk_frame, (LONG64)frame);
    InterlockedExchange(&g_pad_walk_active, active ? 1 : 0);
}

static void hooked_input_set(uint64_t buttons, int32_t lx, int32_t ly, int32_t rx, int32_t ry) {
    if (InterlockedCompareExchange(&g_pad_walk_active, 0, 0) && (lx != 0 || ly != 0)) {
        double mag = sqrt((double)lx * (double)lx + (double)ly * (double)ly);
        if (mag > 15800.0) {
            double s = 15800.0 / mag;
            int32_t nlx = (int32_t)((double)lx * s);
            int32_t nly = (int32_t)((double)ly * s);
            uint64_t now = GetTickCount64();
            if (!g_pad_walk_last_log_ms || now - g_pad_walk_last_log_ms >= 250ull) {
                g_pad_walk_last_log_ms = now;
                riseaim_log("[riseaim/pad] walk_scale btn=%s in=(%d,%d) out=(%d,%d) frame=%llu\n",
                            g_pad_walk_btn[0] ? g_pad_walk_btn : "LB",
                            (int)lx, (int)ly, (int)nlx, (int)nly,
                            (unsigned long long)InterlockedCompareExchange64(&g_pad_walk_frame, 0, 0));
            }
            lx = nlx;
            ly = nly;
        }
    }
    g_input_set_trampoline(buttons, lx, ly, rx, ry);
}

int input_set_hook_install(void) {
    if (g_input_set_installed) return 1;
    HMODULE exe = GetModuleHandleA(NULL);
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "input_set");
    if (!target) {
        riseaim_log("[acthook] skip input_set: missing symbol\n");
        return 0;
    }
    if (!sym_install_x64_detour("input_set", target, (const void *)hooked_input_set,
                                14, &g_input_set_detour, riseaim_log)) {
        riseaim_log("[acthook] skip input_set: detour failed\n");
        return 0;
    }
    g_input_set_trampoline = (fn_input_set)g_input_set_detour.trampoline;
    InterlockedExchange(&g_input_set_installed, 1);
    riseaim_log("[acthook] installed input_set=%p trampoline=%p\n",
                (void *)target, g_input_set_detour.trampoline);
    return 1;
}

void input_set_hook_remove(void) {
    if (!InterlockedCompareExchange(&g_input_set_installed, 0, 0)) return;
    InterlockedExchange(&g_pad_walk_active, 0);
    sym_remove_x64_detour(&g_input_set_detour, riseaim_log);
    InterlockedExchange(&g_input_set_installed, 0);
    Sleep(30);
}

#else
int acthook_filter_ex(uint64_t *hold, uint64_t *pulse, int nvars,
                      uint64_t frame, uint64_t from, uint64_t until,
                      uint64_t strip_mask) {
    (void)hold; (void)pulse; (void)nvars; (void)frame;
    (void)from; (void)until; (void)strip_mask;
    return 0;
}
void acthook_window_ex(uint64_t from, uint64_t until, uint64_t strip_mask) {
    (void)from; (void)until; (void)strip_mask;
}
void acthook_window(uint64_t from, uint64_t until) { (void)from; (void)until; }
uint64_t acthook_suppressed_count(void) { return 0; }
int acthook_installed(void) { return 0; }
int acthook_install(volatile uint64_t *p) { (void)p; return 0; }
void acthook_remove(void) {}
void acthook_set_sample_cb(ActHookSampleCb cb) { (void)cb; }
int input_set_hook_install(void) { return 0; }
void input_set_hook_remove(void) {}
void acthook_set_pad_walk(int active, const char *btn_label, uint64_t frame) {
    (void)active; (void)btn_label; (void)frame;
}
#endif
