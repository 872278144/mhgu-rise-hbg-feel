// Rise Aim · 收刀态左键拔刀。
//
// 宿主不导出收/拔刀状态，因此这里只维护一个保守的本地状态机：进入 HBG
// 狩猎时从收刀态开始；R（拔枪/换弹）只会校正为拔枪，绝不翻转；冲刺
// 校正为收刀。mousecam_active 在这里仅表示狩猎输入视图可用，不代表已拔枪。
// 状态机只决定是否需要注入，注入本身走 MHGU_CONTROL。
#include "leftdraw.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

void leftdraw_state_reset(LeftdrawState *state) {
    state->drawn = 0;
}

int leftdraw_state_step(LeftdrawState *state, int weapon, int hunt_input_active,
                        int r_pressed, int sprint_pressed, int left_pressed) {
    if (weapon != 4) {
        state->drawn = 0;
        return 0;
    }
    if (!hunt_input_active) return 0;

    if (sprint_pressed) state->drawn = 0;
    if (r_pressed) state->drawn = 1;

    if (left_pressed && !state->drawn) {
        state->drawn = 1;
        return 1;
    }
    return 0;
}

const char *leftdraw_injection_command(void) {
    return "act AttackX 8\r\n";
}

int leftdraw_append_command(const char *path) {
    const char *command = leftdraw_injection_command();
    DWORD length = (DWORD)strlen(command);
    DWORD written = 0;
    HANDLE file = CreateFileA(path, FILE_APPEND_DATA,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    BOOL ok = WriteFile(file, command, length, &written, NULL);
    DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    if (ok && written != length) error = ERROR_WRITE_FAULT;
    CloseHandle(file);
    if (error != ERROR_SUCCESS) {
        SetLastError(error);
        return 0;
    }
    return 1;
}
// act AttackX 在实机里出现过"命令被读取但武器没拔出"（可能撞硬直/动作打断）。
// 这里改成真实按键序列：keyev R 1 → 60ms → keyev R 0，与老板手动按 R 完全同一条路径。
int leftdraw_press_r(const char *path) {
    FILE *file = fopen(path, "ab");
    if (!file) return 0;
    if (fputs("keyev R 1\r\n", file) < 0) { fclose(file); return 0; }
    fflush(file);
    Sleep(60);
    if (fputs("keyev R 0\r\n", file) < 0) { fclose(file); return 0; }
    fflush(file);
    fclose(file);
    return 1;
}



int leftdraw_read_control_path(char *out, size_t out_size) {
    if (!out || out_size == 0) return 0;
    out[0] = '\0';
    DWORD length = GetEnvironmentVariableA("MHGU_CONTROL", out, (DWORD)out_size);
    if (length == 0 || length >= out_size) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}

#ifndef LEFTDRAW_TEST

extern void riseaim_log(const char *fmt, ...);
extern int riseaim_hunt_input_active(void);
extern int riseaim_weapon(void);

static volatile LONG g_stop;
static HANDLE g_thread;
static char g_control_path[32768];

static int edge(int vk, int *previous) {
    int down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    int pressed = down && !*previous;
    *previous = down;
    return pressed;
}

static int game_is_foreground(void) {
    HWND window = GetForegroundWindow();
    DWORD process_id = 0;
    if (!window) return 0;
    GetWindowThreadProcessId(window, &process_id);
    return process_id == GetCurrentProcessId();
}

static DWORD WINAPI watcher(LPVOID unused) {
    (void)unused;
    LeftdrawState state;
    int previous_left = 0;
    int previous_r = 0;
    int previous_shift = 0;
    int injections = 0;
    leftdraw_state_reset(&state);

    while (!g_stop) {
        Sleep(8);
        int r_pressed = edge('R', &previous_r);
        int sprint_pressed = edge(VK_SHIFT, &previous_shift);
        int left_pressed = edge(VK_LBUTTON, &previous_left);
        if (!game_is_foreground()) continue;

        int inject = leftdraw_state_step(
            &state,
            riseaim_weapon(),
            riseaim_hunt_input_active(),
            r_pressed,
            sprint_pressed,
            left_pressed);
        if (!inject) continue;

        if (!leftdraw_press_r(g_control_path)) {
            state.drawn = 0;
            riseaim_log("[riseaim/leftdraw] 控制文件追加失败（err=%lu），保持收刀判定",
                        (unsigned long)GetLastError());
            continue;
        }

        injections++;
        riseaim_log("[riseaim/leftdraw] 注入 keyev R（第 %d 次）", injections);
    }
    return 0;
}

void leftdraw_start(int enabled) {
    if (!enabled) {
        riseaim_log("[riseaim/leftdraw] LeftDraw=0，功能关闭");
        return;
    }
    if (!leftdraw_read_control_path(g_control_path, sizeof g_control_path)) {
        riseaim_log("[riseaim/leftdraw] MHGU_CONTROL 缺失或路径过长，功能 fail-closed");
        return;
    }

    g_stop = 0;
    g_thread = CreateThread(NULL, 0, watcher, NULL, 0, NULL);
    if (!g_thread) {
        riseaim_log("[riseaim/leftdraw] watcher 创建失败（err=%lu），功能 fail-closed",
                    (unsigned long)GetLastError());
        return;
    }
    riseaim_log("[riseaim/leftdraw] 已启用，控制文件=%s，命令=keyev R 1/0",
                g_control_path);
}

void leftdraw_stop(void) {
    g_stop = 1;
    if (g_thread) {
        WaitForSingleObject(g_thread, 1200);
        CloseHandle(g_thread);
        g_thread = NULL;
    }
}

#endif
