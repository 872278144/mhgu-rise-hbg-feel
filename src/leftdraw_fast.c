// In-module left-click draw: the daemon supplies state, this thread injects
// ACT_ATTACK_X directly into the port on the physical left-button edge.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "leftdraw_fast.h"
#include "act_hook.h"
#include "keymap.h"

typedef void (*fn_act_inject)(int id, unsigned frames, uint64_t now);
typedef const char *(*fn_input_view_context)(void);
typedef int (*fn_input_view_weapon)(void);

typedef struct LeftdrawSnapshot {
    uint64_t epoch_ms;
    char context[16];
    int weapon;
    int drawn;
    int valid;
} LeftdrawSnapshot;

extern void riseaim_log(const char *fmt, ...);

static fn_act_inject p_act_inject;
static fn_input_view_context p_input_view_context;
static fn_input_view_weapon p_input_view_weapon;
static volatile uint64_t *p_present_count;
static HANDLE g_fast_thread;
static volatile LONG g_fast_stop;
static char g_state_path[32768];
static int g_hook_ok;               // act_sample detour installed (else: release-draw fallback)
static uint64_t g_win_until;        // watcher-thread only: end frame of the open window
static uint64_t g_win_logged;

// Inject a clean X: while the 8 frames run, AttackA is stripped from the
// snapshot (act_hook.c), so a still-held left button cannot make X+A.
static void inject_x(uint64_t frame) {
    if (g_hook_ok) {
        acthook_window(frame, frame + 8);
        g_win_until = frame + 8;
    }
    p_act_inject(2, 8, frame);
}

static uint64_t epoch_ms(void) {
    FILETIME file_time;
    ULARGE_INTEGER value;
    GetSystemTimeAsFileTime(&file_time);
    value.LowPart = file_time.dwLowDateTime;
    value.HighPart = file_time.dwHighDateTime;
    return value.QuadPart / 10000ull - 11644473600000ull;
}

static int foreground_is_this_process(void) {
    HWND window = GetForegroundWindow();
    DWORD process_id = 0;
    if (!window) return 0;
    GetWindowThreadProcessId(window, &process_id);
    return process_id == GetCurrentProcessId();
}

static LeftdrawSnapshot read_snapshot(void) {
    LeftdrawSnapshot snapshot = {0};
    char line[256];
    unsigned long long timestamp = 0;
    FILE *file = fopen(g_state_path, "rb");
    if (!file) return snapshot;
    char *got = fgets(line, sizeof line, file);
    fclose(file);
    if (!got) return snapshot;
    if (sscanf(line, "MHGU-LD %llu ctx=%15[A-Za-z_] weapon=%d drawn=%d",
               &timestamp, snapshot.context, &snapshot.weapon, &snapshot.drawn) != 4)
        return snapshot;
    if (!timestamp || (snapshot.drawn != 0 && snapshot.drawn != 1)) return snapshot;
    snapshot.epoch_ms = (uint64_t)timestamp;
    snapshot.valid = 1;
    return snapshot;
}

int leftdraw_fast_should_inject_on_edge(int rising, int falling,
                                        int snapshot_valid, int drawn) {
    return !rising && falling && snapshot_valid && !drawn;
}

uint64_t leftdraw_fast_retry_frame(uint64_t injected_frame) {
    // act_inject(frame, 8) is active through frame + 7.  Leave frame + 8
    // released so a retry at frame + 9 is a new X press, not one long hold.
    return injected_frame + 9;
}


// 从游戏目录读日志尾部，取最后一条 [actions] 摘要（只在点击时调用，用于取证）。
// 跳过 "[actions]" 前缀，避免日志回声被守护进程误当成最新状态。
static const char *last_actions_text(void) {
    static char buf[4096];
    static char out[400];
    static char path[MAX_PATH];
    if (!path[0]) {
        char dll[MAX_PATH];
        HMODULE self = NULL;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCSTR)(void *)&last_actions_text, &self)) return NULL;
        if (!GetModuleFileNameA(self, dll, MAX_PATH)) return NULL;
        char *slash = strrchr(dll, '\\');
        if (!slash) return NULL;
        *slash = 0;                       // .../engine_modules/riseaim
        slash = strrchr(dll, '\\'); if (!slash) return NULL; *slash = 0;
        slash = strrchr(dll, '\\'); if (!slash) return NULL; *slash = 0;
        snprintf(path, sizeof path, "%s\\log.txt", dll);
    }
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    long startAt = size > (long)(sizeof buf - 1) ? size - (long)(sizeof buf - 1) : 0;
    fseek(f, startAt, SEEK_SET);
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    if (n == 0) return NULL;
    buf[n] = 0;
    char *last = NULL, *p2 = buf;
    while ((p2 = strstr(p2, "[actions]")) != NULL) {
        if (p2 >= buf + 2 && p2[-2] == '|' && p2[-1] == ' ') {
            p2++;
            continue;
        }
        last = p2;
        p2++;
    }
    if (!last) return NULL;
    last += 9;
    while (*last == ' ') last++;
    snprintf(out, sizeof out, "%s", last);
    for (char *q = out; *q; q++) if (*q == '\n' || *q == '\r') { *q = 0; break; }
    return out;
}

static DWORD WINAPI fast_watcher(LPVOID unused) {
    (void)unused;
    LeftdrawSnapshot snapshot = {0};
    uint64_t next_state_read = 0;
    uint64_t last_inject = 0;
    uint64_t last_click_log = 0;
    uint64_t last_stale_note = 0;
    uint64_t retry_until = 0;   // 注入后若状态没变成 drawn，在窗口内重试（冲刺/硬直会拒收）
    uint64_t retry_at_frame = 0;
    int retries = 0;
    int release_armed = 0;
    int last_atk_a_vk = keymap_vk(KM_ATTACK_A);
    int previous_left = keymap_is_down(KM_ATTACK_A);

    while (!g_fast_stop) {
        Sleep(2);
        uint64_t tick = GetTickCount64();
        if (tick >= next_state_read) {
            snapshot = read_snapshot();
            next_state_read = tick + 50;
        }
        // Drawn already: stop suppressing at once, shots must reach the game.
        if (g_hook_ok && snapshot.valid && snapshot.drawn && g_win_until) {
            acthook_window(0, 0);
            g_win_until = 0;
        }
        if (g_win_until && p_present_count && *p_present_count >= g_win_until) {
            uint64_t n = acthook_suppressed_count();
            if (n != g_win_logged) {
                riseaim_log("[leftdraw-fast] suppressed AttackA variants=%llu (window closed)",
                            (unsigned long long)(n - g_win_logged));
                g_win_logged = n;
            }
            g_win_until = 0;
        }

        int cur_vk = keymap_vk(KM_ATTACK_A);
        int left_down = keymap_is_down(KM_ATTACK_A);
        if (cur_vk != last_atk_a_vk) {
            last_atk_a_vk = cur_vk;
            previous_left = left_down;
            release_armed = 0;
        }
        int rising = left_down && !previous_left;
        int falling = !left_down && previous_left;
        previous_left = left_down;
        if (rising) retry_until = 0;  // 新点击接管；按住 A 时绝不补 X

        // 重试：前一段 X 完整释放一帧后，才允许制造新的上沿。
        if (retry_until && p_present_count && *p_present_count >= retry_at_frame) {
            if (!snapshot.valid || snapshot.drawn || tick > retry_until || retries >= 4 ||
                !foreground_is_this_process()) {
                retry_until = 0;
            } else if ((!left_down || g_hook_ok) && p_act_inject && retries < 4) {
                retries++;
                uint64_t fp = *p_present_count;
                inject_x(fp);
                retry_at_frame = leftdraw_fast_retry_frame(fp);
                riseaim_log("[leftdraw-fast] retry %d frame=%llu", retries,
                            (unsigned long long)fp);
            }
        }

        if (falling) {
            if (!release_armed) continue;
            release_armed = 0;
            snapshot = read_snapshot();
            next_state_read = tick + 50;
            // 松手时仍在收刀过渡：不要在纳刀完成后自动补拔。
            if (snapshot.valid && snapshot.drawn) {
                riseaim_log("[leftdraw-fast] skip reason=release_already_drawn");
                continue;
            }
            if (!leftdraw_fast_should_inject_on_edge(rising, falling,
                                                     snapshot.valid, snapshot.drawn) ||
                !p_act_inject || !p_present_count) {
                riseaim_log("[leftdraw-fast] skip reason=release_not_ready valid=%d drawn=%d",
                            snapshot.valid, snapshot.drawn);
                continue;
            }
            if (!foreground_is_this_process()) {
                riseaim_log("[leftdraw-fast] skip reason=release_not_foreground");
                continue;
            }
            const char *ctx2 = p_input_view_context ? p_input_view_context() : NULL;
            int w2 = p_input_view_weapon ? p_input_view_weapon() : -99;
            if (!ctx2 || strcmp(ctx2, "FIELD") != 0 || w2 != 4) {
                riseaim_log("[leftdraw-fast] skip reason=release_live_ctx_weapon ctx=%s weapon=%d",
                            ctx2 ? ctx2 : "?", w2);
                continue;
            }
            uint64_t f2 = *p_present_count;
            inject_x(f2);
            last_inject = tick;
            retry_until = tick + 400;
            retry_at_frame = leftdraw_fast_retry_frame(f2);
            retries = 0;
            riseaim_log("[leftdraw-fast] inject-on-release frame=%llu", (unsigned long long)f2);
            continue;
        }
        if (!rising) continue;
        snapshot = read_snapshot();
        next_state_read = tick + 50;
        if (p_present_count) {
            if (!last_click_log || tick - last_click_log >= 1000) {
                last_click_log = tick;
                const char *last = last_actions_text();
                riseaim_log("[leftdraw-fast] click frame=%llu ctx=%s weapon=%d file_drawn=%d | %s",
                            (unsigned long long)*p_present_count,
                            p_input_view_context ? p_input_view_context() : "?",
                            p_input_view_weapon ? p_input_view_weapon() : -99,
                            snapshot.valid ? (int)snapshot.drawn : -1,
                            last ? last : "(no log line)");
            }
        }
        if (last_inject && tick - last_inject < 120) {
            riseaim_log("[leftdraw-fast] skip reason=debounce");
            continue;
        }
        // 前台判定保留（否则在聊天窗口点一下也会给游戏注入），但每次跳过都要留痕
        if (!foreground_is_this_process()) {
            riseaim_log("[leftdraw-fast] skip reason=not_foreground");
            continue;
        }
        if (!p_act_inject || !p_input_view_context || !p_input_view_weapon || !p_present_count) {
            riseaim_log("[leftdraw-fast] skip reason=missing_symbol");
            continue;
        }
        if (!snapshot.valid) {
            riseaim_log("[leftdraw-fast] skip reason=missing_or_malformed_state");
            continue;
        }
        uint64_t wall = epoch_ms();
        int stale = (snapshot.epoch_ms > wall) || (wall - snapshot.epoch_ms > 300);
        if (stale && tick - last_stale_note > 2000) {
            last_stale_note = tick;
            riseaim_log("[leftdraw-fast] note: state file stale by %lldms, using last known drawn=%d",
                        (long long)(wall - snapshot.epoch_ms), (int)snapshot.drawn);
        }

        const char *context = p_input_view_context();
        int weapon = p_input_view_weapon();
        if (!context || strcmp(context, "FIELD") != 0 || weapon != 4) {
            riseaim_log("[leftdraw-fast] skip reason=live_ctx_weapon ctx=%s weapon=%d",
                        context ? context : "?", weapon);
            continue;
        }
        // The state file is only trusted for `drawn`; ctx/weapon come live from the
        // game (file ctx can lag during sheathe transitions and used to eat clicks).
        if (strcmp(snapshot.context, "FIELD") != 0 || snapshot.weapon != 4)
            riseaim_log("[leftdraw-fast] note: file ctx=%s weapon=%d lags live FIELD/4; using live",
                        snapshot.context, snapshot.weapon);

        if (snapshot.drawn) {
            riseaim_log("[leftdraw-fast] skip reason=already_drawn ctx=%s weapon=%d",
                        context, weapon);
            continue;
        }
        if (g_hook_ok) {
            // AttackA is stripped from the snapshot during the X frames, so
            // inject on the press edge: the game sees a clean X.
            uint64_t fp = *p_present_count;
            inject_x(fp);
            last_inject = tick;
            retry_until = tick + 400;
            retry_at_frame = leftdraw_fast_retry_frame(fp);
            retries = 0;
            riseaim_log("[leftdraw-fast] press-inject frame=%llu", (unsigned long long)fp);
            continue;
        }
        // Fallback (no hook): mouse:left is AttackA, X+A would chord. Only
        // remember the intent and inject a pure X on the release edge.
        release_armed = 1;
        riseaim_log("[leftdraw-fast] armed-release ctx=%s weapon=%d drawn=%d key=%s(vk=0x%X)\n",
                    context, weapon, snapshot.drawn,
                    keymap_label(KM_ATTACK_A), keymap_vk(KM_ATTACK_A));
    }
    return 0;
}

void leftdraw_fast_start(int enabled) {
    if (!enabled) {
        riseaim_log("[leftdraw-fast] ProbeOnly=1, read-only (injection disabled)");
        return;
    }

    HMODULE executable = GetModuleHandleA(NULL);
    p_act_inject = (fn_act_inject)GetProcAddress(executable, "act_inject");
    p_input_view_context =
        (fn_input_view_context)GetProcAddress(executable, "input_view_context");
    p_input_view_weapon =
        (fn_input_view_weapon)GetProcAddress(executable, "input_view_weapon");
    p_present_count = (volatile uint64_t *)GetProcAddress(executable, "g_present_count");
    riseaim_log("[leftdraw-fast] symbols act_inject=%d input_view_context=%d "
                "input_view_weapon=%d g_present_count=%d",
                p_act_inject != NULL, p_input_view_context != NULL,
                p_input_view_weapon != NULL, p_present_count != NULL);

    {
        char nohook[8];
        DWORD nl = GetEnvironmentVariableA("MHGU_RISEAIM_NOHOOK", nohook, sizeof nohook);
        if (nl && nl < sizeof nohook && nohook[0] != '0') {
            riseaim_log("[leftdraw-fast] act_sample hook disabled by env; release-draw fallback");
        } else if (p_act_inject && p_present_count) {
            g_hook_ok = acthook_install(p_present_count);
        }
        riseaim_log("[leftdraw-fast] press-draw=%d", g_hook_ok);
    }

    DWORD length = GetEnvironmentVariableA(
        "MHGU_LEFTDRAW_STATE", g_state_path, (DWORD)sizeof g_state_path);
    if (!length || length >= sizeof g_state_path) {
        strncpy(g_state_path,
                "D:\\MHGU-Mod\\rise-aim\\tools\\leftdraw_state.txt",
                sizeof g_state_path - 1);
        g_state_path[sizeof g_state_path - 1] = '\0';
    }

    g_fast_stop = 0;
    g_fast_thread = CreateThread(NULL, 0, fast_watcher, NULL, 0, NULL);
    if (!g_fast_thread) {
        riseaim_log("[leftdraw-fast] skip reason=thread_create_failed err=%lu",
                    (unsigned long)GetLastError());
        return;
    }
    riseaim_log("[leftdraw-fast] enabled poll=2ms state_cache=50ms stale=300ms key=%s(vk=0x%X) path=%s\n",
                keymap_label(KM_ATTACK_A), keymap_vk(KM_ATTACK_A), g_state_path);
}

void leftdraw_fast_stop(void) {
    g_fast_stop = 1;
    g_hook_ok = 0;
    if (g_fast_thread) {
        WaitForSingleObject(g_fast_thread, 1500);
        CloseHandle(g_fast_thread);
        g_fast_thread = NULL;
    }
    acthook_remove();
}
