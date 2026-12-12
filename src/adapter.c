// Host validation and opt-in diagnostic polling. See docs/BUILD.md.
#include "engine_module_api.h"
#include "sym_resolve.h"
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int  (*fn_weapon)(void);
typedef bool (*fn_active)(void);
typedef void (*fn_status)(void);

extern bool riseaim_probe_snapshot(uint64_t *out_frame, uint16_t *out_aim, uint16_t *out_body,
                                   uint16_t *out_cam_now, uint16_t *out_cam_target, bool *out_has_cam);

static const MhguHost *g_host;
static char g_dir[512];
static char g_ini[600];
static fn_weapon p_weapon;
static fn_active p_active;
static fn_status p_status;
static fn_status p_ivstatus;   // input_view_status：让端口打出当前动作层状态（含收枪/出枪）
static HANDLE g_thread;
static HANDLE g_stop;
static int g_interval_ms = 250;
static int g_enabled = 1;
static int g_probe = 0;
static unsigned long g_lines;

static void module_log(const char *fmt, ...) {
    if (!g_host || !g_host->log) return;
    char buf[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    g_host->log("[riseaim] %s", buf);
}

static int ini_int(const char *key, int def) {
    if (!g_ini[0]) return def;
    return (int)GetPrivateProfileIntA("RiseAim", key, def, g_ini);
}

static int env_bool(const char *name, int def) {
    char value[16];
    DWORD length = GetEnvironmentVariableA(name, value, sizeof value);
    if (!length || length >= sizeof value) return def;
    return atoi(value) != 0;
}

static DWORD WINAPI poller(LPVOID unused) {
    (void)unused;
    do {
        int w = p_weapon ? p_weapon() : -2;
        bool a = p_active ? p_active() : false;
        g_lines++;
        if (p_ivstatus && (g_lines % 16) == 0) p_ivstatus();   // 每 ~4 秒让端口报一次动作层状态
        if (w == 4) {
            uint64_t p_frame = 0;
            uint16_t p_aim = 0, p_body = 0, p_cnow = 0, p_ctgt = 0;
            bool has_cam = false;
            if (riseaim_probe_snapshot(&p_frame, &p_aim, &p_body, &p_cnow, &p_ctgt, &has_cam)) {
                if (has_cam) {
                    module_log("[riseaim/probe] weapon=%d(HBG) active=%d lines=%lu frame=%llu aim=%u body=%u cam_now=%u cam_target=%u\n",
                         w, (int)a, g_lines, (unsigned long long)p_frame, p_aim, p_body, p_cnow, p_ctgt);
                } else {
                    module_log("[riseaim/probe] weapon=%d(HBG) active=%d lines=%lu frame=%llu aim=%u body=%u\n",
                         w, (int)a, g_lines, (unsigned long long)p_frame, p_aim, p_body);
                }
            } else {
                module_log("[riseaim/probe] weapon=%d(HBG) active=%d lines=%lu\n", w, (int)a, g_lines);
            }
            if (p_status) p_status();          // 移植版把相机角度写进它的 log
        } else if ((g_lines % 20) == 0) {
            module_log("[riseaim/probe] weapon=%d active=%d（非重弩，静默轮询）", w, (int)a);
        }
    } while (WaitForSingleObject(g_stop, (DWORD)g_interval_ms) == WAIT_TIMEOUT);
    return 0;
}

static HMODULE host_module(void) {
    // 模块跑在 mhgurecomp.exe 进程里；主模块句柄用 NULL 拿
    return GetModuleHandleA(NULL);
}

static void *sym(HMODULE m, const char *name) {
    void *p = (void *)GetProcAddress(m, name);
    if (!p) module_log("符号缺失：%s（该版本可能改了导出，探针不启用）", name);
    return p;
}

// 由 riseaim.c 在 entry 里调用
bool adapter_start(const MhguHost *host, const char *module_dir) {
    g_host = host;
    if (module_dir) {
        strncpy(g_dir, module_dir, sizeof g_dir - 1);
        snprintf(g_ini, sizeof g_ini, "%s\\rise_aim.ini", g_dir);
    }
    g_enabled = ini_int("Enabled", 1);
    g_probe = env_bool("MHGU_RISEAIM_PROBE_ONLY", ini_int("ProbeOnly", 0));
    int iv = ini_int("ProbeIntervalMs", 250);
    g_interval_ms = iv < 50 ? 50 : (iv > 5000 ? 5000 : iv);

    if (!g_enabled) {
        module_log("Enabled=0，模块不启用");
        return false;
    }
    if (!sym_init_port(host->port_version, g_ini, host->log)) {
        module_log("宿主导出或输入布局校验失败（port=%s），拒绝启用", sym_effective_port());
        return false;
    }

    HMODULE m = host_module();
    p_weapon = (fn_weapon)sym(m, "input_view_weapon");
    p_active = (fn_active)sym(m, "mousecam_active");
    p_status = (fn_status)sym(m, "mousecam_status");
    p_ivstatus = (fn_status)sym(m, "input_view_status");
    if (!p_weapon) {
        module_log("拿不到 input_view_weapon，探针退出（fail-closed）");
        return false;
    }

    /* Diagnostic polling used to call the host status log four times
       per second during normal gameplay, even with tracing disabled. */
    if (!g_probe && !ini_int("CameraDiagnostics", 0)) return true;
    g_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!g_stop) return false;
    g_thread = CreateThread(NULL, 0, poller, NULL, 0, NULL);
    if (!g_thread) {
        CloseHandle(g_stop);
        g_stop = NULL;
        module_log("线程创建失败，探针退出");
        return false;
    }
    module_log("探针已启动：每 %d ms 轮询（ProbeOnly=%d，ini=%s）", g_interval_ms, g_probe, g_ini);
    return true;
}

void adapter_stop(void) {
    if (g_thread) {
        SetEvent(g_stop);
        WaitForSingleObject(g_thread, INFINITE);
        CloseHandle(g_thread);
        g_thread = NULL;
        CloseHandle(g_stop);
        g_stop = NULL;
        module_log("探针停止，共 %lu 行", g_lines);
    }
}

// ---- 给 leftdraw.c 用的两个小接口 ----
void riseaim_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char buf[300];
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    module_log("%s", buf);
}

int riseaim_hunt_input_active(void) {
    return (p_active && p_active()) ? 1 : 0;
}

int riseaim_weapon(void) {
    return p_weapon ? p_weapon() : -1;
}

int adapter_probe_only(void) {
    return g_probe;
}
