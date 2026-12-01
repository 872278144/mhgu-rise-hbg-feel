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

// What act_sample must look like in the supported build.
static const unsigned char k_prologue[16] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,   // push r15,r14,r13,r12
    0x56, 0x57, 0x55, 0x53,                           // push rsi,rdi,rbp,rbx
    0x48, 0x83, 0xEC, 0x68                            // sub rsp,0x68
};

typedef struct { uint64_t hold[ACTHOOK_VARS]; uint64_t pulse[ACTHOOK_VARS]; } SnapHead;
typedef void (*fn_act_sample)(const void *host, SnapHead *out);

static volatile uint64_t *g_frame;
static volatile uint64_t g_from, g_until;
static volatile uint64_t g_strip_mask = ACTHOOK_STRIP_ATTACK_A;
static volatile LONG64 g_suppressed;
static ActHookSampleCb volatile g_sample_cb;
static fn_act_sample g_trampoline;
static unsigned char *g_target;
static unsigned char g_saved[16];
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

static void make_jmp(unsigned char *dst, const void *to) {
    dst[0] = 0xFF; dst[1] = 0x25; dst[2] = dst[3] = dst[4] = dst[5] = 0;
    memcpy(dst + 6, &to, 8);
}

static int swap16(unsigned char *at, const unsigned char *expect, const unsigned char *repl) {
    // 用 lock cmpxchg16b 内联汇编直接做 16 字节 CAS：
    // 既不需要 __sync/__atomic（会拉进 libatomic-1.dll，游戏目录没有 → 模块 error 126 加载失败），
    // 也不依赖只能在 MSVC 下用的 InterlockedCompareExchange128。
    unsigned long long lo = 0, hi = 0;
    memcpy(&lo, expect, 8);
    memcpy(&hi, (const unsigned char *)expect + 8, 8);
    unsigned long long nlo = 0, nhi = 0;
    memcpy(&nlo, repl, 8);
    memcpy(&nhi, (const unsigned char *)repl + 8, 8);
    unsigned char ok;
    __asm__ __volatile__(
        "lock cmpxchg16b %1\n\t"
        "sete %0"
        : "=q"(ok), "+m"(*(volatile unsigned char(*)[16])at), "+a"(lo), "+d"(hi)
        : "b"(nlo), "c"(nhi)
        : "cc", "memory");
    return ok;
}


int acthook_install(volatile uint64_t *present_count) {
    if (g_installed) return 1;
    HMODULE exe = GetModuleHandleA(NULL);
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "act_sample");
    if (!target || !present_count) { riseaim_log("[acthook] skip: no act_sample/g_present_count"); return 0; }
    if (((uintptr_t)target & 15) != 0) { riseaim_log("[acthook] skip: act_sample not 16-aligned"); return 0; }
    if (memcmp(target, k_prologue, 16) != 0) { riseaim_log("[acthook] skip: act_sample prologue differs (other exe build)"); return 0; }

    unsigned char *tramp = (unsigned char *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) { riseaim_log("[acthook] skip: VirtualAlloc failed"); return 0; }
    memcpy(tramp, k_prologue, 16);
    make_jmp(tramp + 16, target + 16);

    unsigned char patch[16];
    make_jmp(patch, (const void *)hooked_act_sample);
    patch[14] = patch[15] = 0x90;

    DWORD old = 0;
    if (!VirtualProtect(target, 16, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        riseaim_log("[acthook] skip: VirtualProtect failed err=%lu", (unsigned long)GetLastError());
        return 0;
    }
    g_frame = present_count;
    g_until = 0;
    g_strip_mask = ACTHOOK_STRIP_ATTACK_A;
    g_trampoline = (fn_act_sample)(void *)tramp;
    g_target = target;
    memcpy(g_saved, k_prologue, 16);
    int ok = swap16(target, k_prologue, patch);
    DWORD ignore;
    VirtualProtect(target, 16, old, &ignore);
    if (!ok) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        g_target = NULL;
        riseaim_log("[acthook] skip: cmpxchg16b failed");
        return 0;
    }
    FlushInstructionCache(GetCurrentProcess(), target, 16);
    g_installed = 1;
    riseaim_log("[acthook] installed act_sample=%p trampoline=%p", (void *)target, (void *)tramp);
    return 1;
}

void acthook_remove(void) {
    if (!g_installed || !g_target) return;
    g_sample_cb = NULL;
    g_until = 0;
    unsigned char patch[16], old_bytes[16];
    make_jmp(patch, (const void *)hooked_act_sample);
    patch[14] = patch[15] = 0x90;
    memcpy(old_bytes, g_saved, 16);
    DWORD old = 0, ignore;
    if (VirtualProtect(g_target, 16, PAGE_EXECUTE_READWRITE, &old)) {
        swap16(g_target, patch, old_bytes);
        VirtualProtect(g_target, 16, old, &ignore);
        FlushInstructionCache(GetCurrentProcess(), g_target, 16);
    }
    g_installed = 0;
    Sleep(50);   // let a call already inside the wrapper return before the DLL goes
    riseaim_log("[acthook] removed suppressed_total=%llu", (unsigned long long)g_suppressed);
}

/* ---- input_set detour for gamepad slow-walk scaling ---- */
static const unsigned char k_input_set_prologue[18] = {
    0x41, 0x57, 0x41, 0x56,                         // push r15, r14
    0x56, 0x57, 0x55, 0x53,                         // push rsi, rdi, rbp, rbx
    0x48, 0x83, 0xEC, 0x28,                         // sub rsp, 0x28
    0x44, 0x89, 0xCE,                               // mov esi, r9d
    0x44, 0x89, 0xC7                                // mov edi, r8d
};

typedef void (*fn_input_set)(uint64_t buttons, int32_t lx, int32_t ly, int32_t rx, int32_t ry);
static fn_input_set g_input_set_trampoline;
static unsigned char *g_input_set_target;
static unsigned char g_input_set_saved[16];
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
    if (((uintptr_t)target & 15) != 0) {
        riseaim_log("[acthook] skip input_set: not 16-aligned\n");
        return 0;
    }
    if (memcmp(target, k_input_set_prologue, sizeof k_input_set_prologue) != 0) {
        riseaim_log("[acthook] skip input_set: prologue differs\n");
        return 0;
    }
    unsigned char *tramp = (unsigned char *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return 0;
    memcpy(tramp, k_input_set_prologue, sizeof k_input_set_prologue);
    make_jmp(tramp + sizeof k_input_set_prologue, target + sizeof k_input_set_prologue);

    unsigned char patch[16];
    make_jmp(patch, (const void *)hooked_input_set);
    patch[14] = patch[15] = 0x90;

    DWORD old = 0;
    if (!VirtualProtect(target, 16, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return 0;
    }
    g_input_set_trampoline = (fn_input_set)(void *)tramp;
    g_input_set_target = target;
    memcpy(g_input_set_saved, target, 16);
    int ok = swap16(target, g_input_set_saved, patch);
    DWORD ignore;
    VirtualProtect(target, 16, old, &ignore);
    if (!ok) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        g_input_set_target = NULL;
        return 0;
    }
    FlushInstructionCache(GetCurrentProcess(), target, 16);
    InterlockedExchange(&g_input_set_installed, 1);
    riseaim_log("[acthook] installed input_set=%p trampoline=%p\n", (void *)target, (void *)tramp);
    return 1;
}

void input_set_hook_remove(void) {
    if (!InterlockedCompareExchange(&g_input_set_installed, 0, 0) || !g_input_set_target) return;
    InterlockedExchange(&g_pad_walk_active, 0);
    unsigned char patch[16];
    make_jmp(patch, (const void *)hooked_input_set);
    patch[14] = patch[15] = 0x90;
    DWORD old = 0, ignore;
    if (VirtualProtect(g_input_set_target, 16, PAGE_EXECUTE_READWRITE, &old)) {
        swap16(g_input_set_target, patch, g_input_set_saved);
        VirtualProtect(g_input_set_target, 16, old, &ignore);
        FlushInstructionCache(GetCurrentProcess(), g_input_set_target, 16);
    }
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
