#include "version.h"
// Windows engine module. See docs/BUILD.md for the complete build and tests.
#include "engine_module_api.h"
#include "keymap.h"
#include "leftdraw_fast.h"
#include "pad_config.h"
#include "pad_menu.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const MhguHost *g_host;
static char g_dir[512];

// adapter.c
bool adapter_start(const MhguHost *host, const char *module_dir);
void adapter_stop(void);
int adapter_probe_only(void);

// reload_wheel.c
void reload_wheel_start(const char *module_dir, int enabled);
void reload_wheel_stop(void);
void aim_strafe_start(const MhguHost *host, int enabled);
void aim_strafe_stop(void);
void riseaim_jump_trace_start(const MhguHost *host);
void riseaim_jump_trace_stop(void);

static void module_log(const char *fmt, ...) {
    if (!g_host || !g_host->log) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    g_host->log("[riseaim] %s", buf);
}

static void on_shutdown(void) {
    riseaim_jump_trace_stop();
    pad_menu_stop();
    aim_strafe_stop();
    reload_wheel_stop();
    leftdraw_fast_stop();
    adapter_stop();
    module_log("shutdown（游戏正常退出）");
}

MHGU_ENGINE_MODULE_EXPORT const uint32_t mhgu_engine_module_api = MHGU_ENGINE_MODULE_API;

MHGU_ENGINE_MODULE_EXPORT bool mhgu_engine_module_entry(const MhguHost *host, MhguEngineModule *out) {
    if (!host || !out || host->api < MHGU_ENGINE_MODULE_API ||
        !host->module_dir || !host->log || strlen(host->module_dir) >= sizeof g_dir) return false;
    g_host = host;
    memcpy(g_dir, host->module_dir, strlen(host->module_dir) + 1);
    module_log(RISEAIM_VERSION " · api=%u · port=%s · dir=%s\n",
         host->api, host->port_version ? host->port_version : "?", g_dir);

    if (!adapter_start(host, g_dir)) {
        module_log("adapter 未启用，模块按 fail-closed 卸载");
        return false;
    }

    // 自包含左键拔刀：直接从 guest 内存读取 PL_DRAWN，物理左键边沿注入 AttackX。
    // ProbeOnly=1 保持全路径只读。
    keymap_init(g_dir);
    pad_config_init(g_dir);
    pad_layout_poll_sdl(1);
    leftdraw_fast_start(!adapter_probe_only());
    reload_wheel_start(g_dir, !adapter_probe_only());
    aim_strafe_start(host, !adapter_probe_only());
    pad_menu_start(!adapter_probe_only());
    riseaim_jump_trace_start(host);

    out->name = "Rise Aim " RISEAIM_VERSION;
    out->shutdown = on_shutdown;
    return true;   // false 会被宿主立刻卸载
}
