// Rise Aim —— MHGU 重弩手感模块（阶段 0：只验证加载链路）
//
// 这是 engine module，不是 mod、也不是 Forge 插件：
//   引擎模块跑在移植版进程里，只能通过 runtime/engine_module_api.h 这一份稳定 API 与宿主对话。
// 阶段 0 的目标只有一个：证明「DLL 能被加载、能读 ini、能写日志」。
// 阶段 1 才往里填鼠标数学（线性 raw count → 角度）与 FOV。
//
// 构建（MSYS2 UCRT64）：
//   clang -shared -O2 -o riseaim.dll riseaim.c
//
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

static void logf(const char *fmt, ...) {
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
    logf("shutdown（游戏正常退出）");
}

MHGU_ENGINE_MODULE_EXPORT const uint32_t mhgu_engine_module_api = MHGU_ENGINE_MODULE_API;

MHGU_ENGINE_MODULE_EXPORT bool mhgu_engine_module_entry(const MhguHost *host, MhguEngineModule *out) {
    g_host = host;
    if (host->module_dir) {
        strncpy(g_dir, host->module_dir, sizeof g_dir - 1);
    }
    logf("v1.1.5 · api=%u · port=%s · dir=%s\n",
         host->api, host->port_version ? host->port_version : "?", g_dir);

    // 读一个 ini key（阶段 1 会读 MaxTurnRateDeg / AimFOV / Sensitivity）
    char val[128];
    if (host->setting && host->setting("AimFOV", val, sizeof val)) {
        logf("读到 ini 的 AimFOV = %s", val);
    } else {
        logf("ini 里没有 AimFOV（阶段1 会自己写一份 rise_aim.ini）");
    }

    if (!adapter_start(host, g_dir)) {
        logf("adapter 未启用，模块按 fail-closed 卸载");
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

    out->name = "Rise Aim (phase 1 probe + leftdraw)";
    out->shutdown = on_shutdown;
    return true;   // false 会被宿主立刻卸载
}
