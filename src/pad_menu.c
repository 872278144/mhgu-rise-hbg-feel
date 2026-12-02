#include "pad_menu.h"
#include "pad_config.h"

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern void riseaim_log(const char *fmt, ...);

/* Verified offsets from MHGURecomp/third_party/cimgui/cimgui.h */
#define IMGUI_WINDOW_POS_OFFSET       0x28u
#define IMGUI_WINDOW_SIZE_OFFSET      0x30u
#define IMGUI_WINDOW_ACTIVE_OFFSET    204u
#define IMGUI_VIEWPORT_WORKPOS_OFFSET 32u
#define IMGUI_VIEWPORT_WORKSZ_OFFSET  40u
#define IMGUI_COND_FIRST_USE_EVER     (1 << 2)
#define IMGUI_COND_APPEARING          (1 << 3)
#define IMGUI_COND_ALWAYS             (1 << 0)
#define IMGUI_WIN_NOCOLLAPSE       (1 << 5)
#define IMGUI_TREENODE_DEFAULT_OPEN (1 << 5)
#define IMGUI_TBL_ROW_BG           (1 << 6)
#define IMGUI_TBL_BORDERS_INNER_H  (1 << 7)
#define IMGUI_COL_WIDTH_STRETCH    (1 << 3)
#define IMGUI_COL_WIDTH_FIXED      (1 << 4)
#define IMGUI_KEY_ESCAPE           526
#define IMGUI_STYLEVAR_FRAME_PAD   11
#define IMGUI_STYLEVAR_CELL_PAD    17

#define FORGE_IMGUI_RENDER      1
#define FORGE_IMGUI_FREE_RENDER 2

typedef struct PadImVec2 { float x, y; } PadImVec2;
typedef struct PadImVec4 { float x, y, z, w; } PadImVec4;

typedef bool  (*fn_igBegin)(const char *name, bool *p_open, int flags);
typedef void  (*fn_igEnd)(void);
typedef void  (*fn_igSetNextWindowPos)(PadImVec2 pos, int cond, PadImVec2 pivot);
typedef void  (*fn_igSetNextWindowSize)(PadImVec2 size, int cond);
typedef void  (*fn_igSetNextWindowFocus)(void);
typedef void  (*fn_igText)(const char *fmt, ...);
typedef void  (*fn_igTextColored)(PadImVec4 col, const char *fmt, ...);
typedef void  (*fn_igTextWrapped)(const char *fmt, ...);
typedef void  (*fn_igSeparator)(void);
typedef void  (*fn_igSeparatorText)(const char *label);
typedef void  (*fn_igSameLine)(float offset_x, float spacing);
typedef void  (*fn_igSpacing)(void);
typedef bool  (*fn_igButton)(const char *label, PadImVec2 size);
typedef bool  (*fn_igSmallButton)(const char *label);
typedef void  (*fn_igPushID_Int)(int id);
typedef void  (*fn_igPopID)(void);
typedef bool  (*fn_igBeginTable)(const char *id, int cols, int flags, PadImVec2 outer_size, float inner_w);
typedef void  (*fn_igEndTable)(void);
typedef void  (*fn_igTableSetupColumn)(const char *label, int flags, float width, unsigned int user_id);
typedef void  (*fn_igTableHeadersRow)(void);
typedef void  (*fn_igTableNextRow)(int row_flags, float min_h);
typedef bool  (*fn_igTableSetColumnIndex)(int col);
typedef void  (*fn_igAlignTextToFramePadding)(void);
typedef bool  (*fn_igIsKeyPressed_Bool)(int key, bool repeat);
typedef void *(*fn_igFindWindowByName)(const char *name);
typedef void *(*fn_igGetCurrentWindow)(void);
typedef void  (*fn_igBringWindowToFocusFront)(void *window);
typedef void  (*fn_igBringWindowToDisplayFront)(void *window);
typedef bool  (*fn_igCollapsingHeader_TreeNodeFlags)(const char *label, int flags);
typedef void *(*fn_igGetMainViewport)(void);
typedef void  (*fn_igPushStyleVar_Vec2)(int idx, PadImVec2 val);
typedef void  (*fn_igPopStyleVar)(int count);

static fn_igBegin p_igBegin;
static fn_igEnd p_igEnd;
static fn_igSetNextWindowPos p_igSetNextWindowPos;
static fn_igSetNextWindowSize p_igSetNextWindowSize;
static fn_igSetNextWindowFocus p_igSetNextWindowFocus;
static fn_igText p_igText;
static fn_igTextColored p_igTextColored;
static fn_igTextWrapped p_igTextWrapped;
static fn_igSeparator p_igSeparator;
static fn_igSeparatorText p_igSeparatorText;
static fn_igSameLine p_igSameLine;
static fn_igSpacing p_igSpacing;
static fn_igButton p_igButton;
static fn_igSmallButton p_igSmallButton;
static fn_igPushID_Int p_igPushID_Int;
static fn_igPopID p_igPopID;
static fn_igBeginTable p_igBeginTable;
static fn_igEndTable p_igEndTable;
static fn_igTableSetupColumn p_igTableSetupColumn;
static fn_igTableHeadersRow p_igTableHeadersRow;
static fn_igTableNextRow p_igTableNextRow;
static fn_igTableSetColumnIndex p_igTableSetColumnIndex;
static fn_igAlignTextToFramePadding p_igAlignTextToFramePadding;
static fn_igIsKeyPressed_Bool p_igIsKeyPressed;
static fn_igFindWindowByName p_igFindWindowByName;
static fn_igGetCurrentWindow p_igGetCurrentWindow;
static fn_igBringWindowToFocusFront p_igBringWindowToFocusFront;
static fn_igBringWindowToDisplayFront p_igBringWindowToDisplayFront;
static fn_igCollapsingHeader_TreeNodeFlags p_igCollapsingHeader;
static fn_igGetMainViewport p_igGetMainViewport;
static fn_igPushStyleVar_Vec2 p_igPushStyleVar_Vec2;
static fn_igPopStyleVar p_igPopStyleVar;

typedef void (*fn_forge_imgui_run)(void *cpu, int kind);
typedef int  (*fn_forge_plugin_titles)(const char **out, int max);

static fn_forge_imgui_run g_fir_tramp;
static unsigned char *g_fir_target;
static unsigned char g_fir_saved[16];
static volatile LONG g_fir_installed;

static fn_forge_plugin_titles g_fpt_tramp;
static unsigned char *g_fpt_target;
static unsigned char g_fpt_saved[16];
static volatile LONG g_fpt_installed;

static volatile LONG g_menu_enabled;
static SRWLOCK g_cap_lock = SRWLOCK_INIT;
static volatile LONG g_cap_active;
static int g_cap_action = -1;
static int g_cap_slot = 0;
static int g_cap_first_btn = 0;
static int g_cap_has_pending = 0;
static int g_cap_pending_btn = 0;
static int g_cap_pending_mod = 0;

static bool g_win_open = true;
static int g_prev_forge_active = 0;
static int g_focus_req = 0;
static int g_open_logged = 0;
static int g_has_cur_pos = 0;
static int g_cur_pos_x = 0;
static int g_cur_pos_y = 0;
static int g_last_saved_x = 0;
static int g_last_saved_y = 0;
static int g_has_saved_pos = 0;
static uint64_t g_last_pos_save_ms = 0;
static char g_ui_msg[256];
static int g_ui_msg_err = 0;

int pad_menu_is_capturing(void) {
    return InterlockedCompareExchange(&g_cap_active, 0, 0) != 0;
}

static int first_bit_btn(unsigned int mask, int exclude_btn) {
    for (int b = 1; b < PAD_BTN_PHYS_COUNT; b++) {
        if (b == exclude_btn) continue;
        if ((mask >> b) & 1u) return b;
    }
    return 0;
}

static int resolve_capture_mod(int held_btn) {
    PadConfig cfg;
    pad_config_get(&cfg);
    if (held_btn == (int)cfg.keys[PAD_ACT_FUNC][0] ||
        (cfg.keys[PAD_ACT_FUNC][1] != PAD_BTN_NONE && held_btn == (int)cfg.keys[PAD_ACT_FUNC][1])) {
        return PAD_BTN_FUNC;
    }
    return held_btn;
}

void pad_menu_feed_capture(int pad_btn) {
    if (pad_btn <= PAD_BTN_NONE || pad_btn >= PAD_BTN_PHYS_COUNT) return;
    AcquireSRWLockExclusive(&g_cap_lock);
    if (InterlockedCompareExchange(&g_cap_active, 0, 0)) {
        g_cap_pending_btn = pad_btn;
        g_cap_pending_mod = 0;
        g_cap_first_btn = 0;
        g_cap_has_pending = 1;
        InterlockedExchange(&g_cap_active, 0);
    }
    ReleaseSRWLockExclusive(&g_cap_lock);
}

void pad_menu_feed_capture_mask(unsigned int raw_mask, unsigned int cap_edges) {
    AcquireSRWLockExclusive(&g_cap_lock);
    if (!InterlockedCompareExchange(&g_cap_active, 0, 0)) {
        ReleaseSRWLockExclusive(&g_cap_lock);
        return;
    }
    if (g_cap_action == PAD_ACT_FUNC) {
        int b = first_bit_btn(cap_edges, 0);
        if (b) {
            g_cap_pending_btn = b;
            g_cap_pending_mod = 0;
            g_cap_first_btn = 0;
            g_cap_has_pending = 1;
            InterlockedExchange(&g_cap_active, 0);
        }
        ReleaseSRWLockExclusive(&g_cap_lock);
        return;
    }

    if (g_cap_first_btn == 0) {
        int b = first_bit_btn(cap_edges, 0);
        if (b) {
            int other = first_bit_btn(raw_mask, b);
            if (other) {
                g_cap_pending_btn = b;
                g_cap_pending_mod = resolve_capture_mod(other);
                g_cap_first_btn = 0;
                g_cap_has_pending = 1;
                InterlockedExchange(&g_cap_active, 0);
            } else {
                g_cap_first_btn = b;
            }
        }
    } else {
        int b2 = first_bit_btn(cap_edges, g_cap_first_btn);
        if (b2 && ((raw_mask >> g_cap_first_btn) & 1u)) {
            g_cap_pending_btn = b2;
            g_cap_pending_mod = resolve_capture_mod(g_cap_first_btn);
            g_cap_first_btn = 0;
            g_cap_has_pending = 1;
            InterlockedExchange(&g_cap_active, 0);
        } else if (((raw_mask >> g_cap_first_btn) & 1u) == 0u) {
            g_cap_pending_btn = g_cap_first_btn;
            g_cap_pending_mod = 0;
            g_cap_first_btn = 0;
            g_cap_has_pending = 1;
            InterlockedExchange(&g_cap_active, 0);
        }
    }
    ReleaseSRWLockExclusive(&g_cap_lock);
}

static void start_capture(int act, int slot) {
    AcquireSRWLockExclusive(&g_cap_lock);
    g_cap_action = act;
    g_cap_slot = slot;
    g_cap_first_btn = 0;
    g_cap_has_pending = 0;
    g_cap_pending_btn = 0;
    g_cap_pending_mod = 0;
    InterlockedExchange(&g_cap_active, 1);
    ReleaseSRWLockExclusive(&g_cap_lock);
}

static void cancel_capture(void) {
    AcquireSRWLockExclusive(&g_cap_lock);
    g_cap_action = -1;
    g_cap_first_btn = 0;
    g_cap_has_pending = 0;
    g_cap_pending_mod = 0;
    InterlockedExchange(&g_cap_active, 0);
    ReleaseSRWLockExclusive(&g_cap_lock);
}

static void process_pending_capture(void) {
    int has = 0, act = -1, slot = 0, btn = 0, mod = 0;
    AcquireSRWLockExclusive(&g_cap_lock);
    if (g_cap_has_pending) {
        has = 1;
        act = g_cap_action;
        slot = g_cap_slot;
        btn = g_cap_pending_btn;
        mod = g_cap_pending_mod;
        g_cap_has_pending = 0;
        g_cap_action = -1;
        g_cap_first_btn = 0;
    }
    ReleaseSRWLockExclusive(&g_cap_lock);

    if (has && act >= 0 && act < PAD_ACT_COUNT) {
        char err[256] = "";
        if (pad_config_set_slot_combo((PadAction)act, slot, (PadButton)btn, (PadButton)mod, err, sizeof err)) {
            PadConfig tmp;
            pad_config_get(&tmp);
            char vdesc[48];
            pad_config_format_slot_ui(&tmp, (PadAction)act, slot, vdesc, sizeof vdesc);
            snprintf(g_ui_msg, sizeof g_ui_msg, "已保存 / Saved: %s -> %s",
                     pad_action_ini_key((PadAction)act), vdesc);
            g_ui_msg_err = 0;
        } else {
            snprintf(g_ui_msg, sizeof g_ui_msg, "%s", err[0] ? err : "按键冲突 / Conflict");
            g_ui_msg_err = 1;
        }
    }
}

static int button_used_elsewhere(const PadConfig *cfg, PadAction self_act, int self_slot, PadButton b) {
    if (b == PAD_BTN_NONE) return 0;
    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        for (int s = 0; s < 2; s++) {
            if ((int)a == (int)self_act && s == self_slot) continue;
            if (cfg->combo[a][s] != PAD_BTN_NONE) continue;
            if (b == PAD_BTN_B &&
                ((self_act == PAD_ACT_CROUCH && a == PAD_ACT_INTERACT) ||
                 (self_act == PAD_ACT_INTERACT && a == PAD_ACT_CROUCH))) {
                continue;
            }
            if (cfg->keys[a][s] == b) return 1;
        }
    }
    return 0;
}

static PadButton next_free_button(const PadConfig *cfg, PadAction act, int slot, int dir) {
    int cur = (int)cfg->keys[act][slot];
    int total = PAD_BTN_PHYS_COUNT; /* 0..14 */
    for (int step = 1; step < total; step++) {
        int cand = (cur + dir * step) % total;
        if (cand < 0) cand += total;
        if (cand == PAD_BTN_NONE && slot == 0) continue; /* primary prefers a bound key, unless cleared explicitly */
        if (cand == PAD_BTN_NONE || !button_used_elsewhere(cfg, act, slot, (PadButton)cand)) {
            return (PadButton)cand;
        }
    }
    return (PadButton)cur;
}

static void step_slot(const PadConfig *cfg, PadAction act, int slot, int dir) {
    PadButton nb = next_free_button(cfg, act, slot, dir);
    if (nb == cfg->keys[act][slot]) return;
    char err[256] = "";
    if (pad_config_set_slot(act, slot, nb, err, sizeof err)) {
        snprintf(g_ui_msg, sizeof g_ui_msg, "已保存 / Saved: %s -> %s",
                 pad_action_ini_key(act), pad_button_name(nb));
        g_ui_msg_err = 0;
    } else {
        snprintf(g_ui_msg, sizeof g_ui_msg, "%s", err);
        g_ui_msg_err = 1;
    }
}

static float current_ui_scale_ex(float *out_work_x, float *out_work_y,
                                 float *out_work_w, float *out_work_h) {
    float wx = 0.0f, wy = 0.0f, ww = 1280.0f, wh = 720.0f;
    if (p_igGetMainViewport) {
        const unsigned char *vp = (const unsigned char *)p_igGetMainViewport();
        if (vp) {
            PadImVec2 wpos, wsz;
            memcpy(&wpos, vp + IMGUI_VIEWPORT_WORKPOS_OFFSET, sizeof wpos);
            memcpy(&wsz, vp + IMGUI_VIEWPORT_WORKSZ_OFFSET, sizeof wsz);
            wx = wpos.x;
            wy = wpos.y;
            if (wsz.x > 200.0f) ww = wsz.x;
            if (wsz.y > 100.0f) wh = wsz.y;
        }
    }
    if (out_work_x) *out_work_x = wx;
    if (out_work_y) *out_work_y = wy;
    if (out_work_w) *out_work_w = ww;
    if (out_work_h) *out_work_h = wh;
    float s = wh / 720.0f;
    return s > 1.0f ? s : 1.0f;
}

static void draw_gamepad_contents(float sc, const char *table_id) {
    PadConfig cfg;
    pad_config_get(&cfg);

    PadImVec4 col_title = {0.45f, 0.85f, 1.0f, 1.0f};
    PadImVec4 col_ok    = {0.40f, 0.92f, 0.45f, 1.0f};
    PadImVec4 col_warn  = {1.00f, 0.82f, 0.25f, 1.0f};
    PadImVec4 col_err   = {1.00f, 0.38f, 0.38f, 1.0f};
    PadImVec4 col_dim   = {0.72f, 0.78f, 0.86f, 1.0f};

    p_igTextColored(col_title, "崛起重弩手感 Mod v1.1.2 · 手柄自定义键位");
    p_igTextColored(col_dim, "配置文件: engine_modules/riseaim/rise_aim.ini [Gamepad] (即时生效 · 仅任务内持重弩时生效 · 键鼠不受影响)");
    p_igSeparator();

    if (InterlockedCompareExchange(&g_cap_active, 0, 0)) {
        if (g_cap_action != PAD_ACT_FUNC) {
            p_igTextColored(col_warn, "请按手柄按键绑定 [%s] 槽位 %d（支持单键或组合键，如按住 LB/RB 再按 X/Y/A/B）... (Esc 取消)",
                            pad_action_label((PadAction)g_cap_action), g_cap_slot + 1);
        } else {
            p_igTextColored(col_warn, "请按手柄按键以绑定 [%s] 槽位 %d（单个修饰键）... (按 Esc 取消)",
                            pad_action_label((PadAction)g_cap_action), g_cap_slot + 1);
        }
    } else if (cfg.has_conflict || cfg.has_error || cfg.status_is_err) {
        p_igTextColored(col_err, "状态: %s", cfg.status_msg[0] ? cfg.status_msg : "配置错误");
    } else if (g_ui_msg[0]) {
        p_igTextColored(g_ui_msg_err ? col_err : col_ok, "状态: %s", g_ui_msg);
    } else if (cfg.status_msg[0]) {
        p_igTextColored(col_ok, "状态: %s", cfg.status_msg);
    } else {
        p_igTextColored(col_ok, "状态: 已就绪 (默认崛起重弩手感)");
    }

    PadImVec2 tbl_sz = {0.0f, 0.0f};
    int tbl_flags = IMGUI_TBL_BORDERS_INNER_H | IMGUI_TBL_ROW_BG;
    int pushed_vars = 0;
    if (p_igPushStyleVar_Vec2 && p_igPopStyleVar) {
        PadImVec2 cpad = {4.0f * sc, 2.0f * sc};
        PadImVec2 fpad = {4.0f * sc, 2.0f * sc};
        p_igPushStyleVar_Vec2(IMGUI_STYLEVAR_CELL_PAD, cpad);
        p_igPushStyleVar_Vec2(IMGUI_STYLEVAR_FRAME_PAD, fpad);
        pushed_vars = 2;
    }
    if (p_igBeginTable(table_id, 3, tbl_flags, tbl_sz, 0.0f)) {
        p_igTableSetupColumn("动作 / Action", IMGUI_COL_WIDTH_STRETCH, 0.0f, 0);
        p_igTableSetupColumn("主键 / Key 1", IMGUI_COL_WIDTH_FIXED, 238.0f * sc, 0);
        p_igTableSetupColumn("副键 / Key 2", IMGUI_COL_WIDTH_FIXED, 272.0f * sc, 0);
        p_igTableHeadersRow();

        for (int a = 0; a < PAD_ACT_COUNT; a++) {
            p_igTableNextRow(0, 0.0f);
            p_igPushID_Int(a);

            p_igTableSetColumnIndex(0);
            p_igAlignTextToFramePadding();
            p_igText("%s", pad_action_label((PadAction)a));

            /* Column 1: Primary slot (0) */
            p_igTableSetColumnIndex(1);
            if (p_igSmallButton("<##p0")) step_slot(&cfg, (PadAction)a, 0, -1);
            p_igSameLine(0.0f, 4.0f * sc);
            int cap0 = (InterlockedCompareExchange(&g_cap_active, 0, 0) && g_cap_action == a && g_cap_slot == 0);
            char s0[48], lbl0[80];
            pad_config_format_slot_ui(&cfg, (PadAction)a, 0, s0, sizeof s0);
            snprintf(lbl0, sizeof lbl0, "%s##b0", cap0 ? "等待按键..." : s0);
            PadImVec2 bsz0 = {140.0f * sc, 0.0f};
            if (p_igButton(lbl0, bsz0)) start_capture(a, 0);
            p_igSameLine(0.0f, 4.0f * sc);
            if (p_igSmallButton(">##n0")) step_slot(&cfg, (PadAction)a, 0, 1);

            /* Column 2: Secondary slot (1) */
            p_igTableSetColumnIndex(2);
            if (p_igSmallButton("<##p1")) step_slot(&cfg, (PadAction)a, 1, -1);
            p_igSameLine(0.0f, 4.0f * sc);
            int cap1 = (InterlockedCompareExchange(&g_cap_active, 0, 0) && g_cap_action == a && g_cap_slot == 1);
            char s1[48], lbl1[80];
            pad_config_format_slot_ui(&cfg, (PadAction)a, 1, s1, sizeof s1);
            snprintf(lbl1, sizeof lbl1, "%s##b1", cap1 ? "等待按键..." : s1);
            PadImVec2 bsz1 = {140.0f * sc, 0.0f};
            if (p_igButton(lbl1, bsz1)) start_capture(a, 1);
            p_igSameLine(0.0f, 4.0f * sc);
            if (p_igSmallButton(">##n1")) step_slot(&cfg, (PadAction)a, 1, 1);
            p_igSameLine(0.0f, 4.0f * sc);
            if (p_igSmallButton("X##c1")) {
                char err[256] = "";
                if (pad_config_set_slot((PadAction)a, 1, PAD_BTN_NONE, err, sizeof err)) {
                    snprintf(g_ui_msg, sizeof g_ui_msg, "已清空副键: %s", pad_action_ini_key((PadAction)a));
                    g_ui_msg_err = 0;
                }
            }

            p_igPopID();
        }
        p_igEndTable();
    }
    if (pushed_vars && p_igPopStyleVar) {
        p_igPopStyleVar(pushed_vars);
    }

    p_igSeparator();
    PadImVec2 btn_reset = {180.0f * sc, 0.0f};
    if (p_igButton("恢复默认 / Reset Defaults", btn_reset)) {
        cancel_capture();
        char err[256] = "";
        pad_config_reset_defaults(err, sizeof err);
        snprintf(g_ui_msg, sizeof g_ui_msg, "已恢复默认崛起键位 (L3蹲下/B蹲射/R3锁定/LB功能键/RB+XYB狩技)");
        g_ui_msg_err = 0;
    }
    p_igSameLine(0.0f, 12.0f * sc);
    PadImVec2 btn_reload = {180.0f * sc, 0.0f};
    if (p_igButton("重新加载 / Reload INI", btn_reload)) {
        cancel_capture();
        if (pad_config_reload_now()) {
            snprintf(g_ui_msg, sizeof g_ui_msg, "已从 rise_aim.ini 重新加载");
            g_ui_msg_err = 0;
        } else {
            snprintf(g_ui_msg, sizeof g_ui_msg, "INI 存在冲突或错误，已保留安全配置");
            g_ui_msg_err = 1;
        }
    }
}

static void maybe_save_window_pos(int force) {
    if (!g_has_cur_pos) return;
    if (g_has_saved_pos && g_cur_pos_x == g_last_saved_x && g_cur_pos_y == g_last_saved_y) return;
    uint64_t now = GetTickCount64();
    if (!force && g_last_pos_save_ms && now - g_last_pos_save_ms < 300ull) return;
    if (pad_config_set_menu_pos(g_cur_pos_x, g_cur_pos_y, NULL, 0)) {
        g_last_saved_x = g_cur_pos_x;
        g_last_saved_y = g_cur_pos_y;
        g_has_saved_pos = 1;
        g_last_pos_save_ms = now;
    }
}

static void draw_gamepad_window(void) {
    PadConfig cfg;
    pad_config_get(&cfg);

    float wx = 0.0f, wy = 0.0f, ww = 1280.0f, wh = 720.0f;
    float sc = current_ui_scale_ex(&wx, &wy, &ww, &wh);
    float win_w = 800.0f * sc;
    float win_h = 700.0f * sc;
    if (win_w > ww - 16.0f) win_w = ww - 16.0f;
    if (win_h > wh - 16.0f) win_h = wh - 16.0f;

    PadImVec2 pos = {wx + 60.0f * sc, wy + 10.0f * sc};
    if (cfg.has_menu_pos) {
        pos.x = (float)cfg.menu_pos_x;
        pos.y = (float)cfg.menu_pos_y;
        g_last_saved_x = cfg.menu_pos_x;
        g_last_saved_y = cfg.menu_pos_y;
        g_has_saved_pos = 1;
    } else if (p_igFindWindowByName) {
        const unsigned char *fw = (const unsigned char *)p_igFindWindowByName("forge");
        if (fw) {
            PadImVec2 fpos, fsz;
            memcpy(&fpos, fw + IMGUI_WINDOW_POS_OFFSET, sizeof fpos);
            memcpy(&fsz, fw + IMGUI_WINDOW_SIZE_OFFSET, sizeof fsz);
            float cand_x = fpos.x + fsz.x + 20.0f * sc;
            if (cand_x + win_w <= wx + ww - 8.0f) {
                pos.x = cand_x;
                pos.y = fpos.y;
            }
        }
    }

    if (pos.x < wx) pos.x = wx;
    if (pos.y < wy) pos.y = wy;
    if (pos.x + win_w > wx + ww) pos.x = wx + ww - win_w;
    if (pos.y + win_h > wy + wh) pos.y = wy + wh - win_h;
    if (pos.x < wx) pos.x = wx;
    if (pos.y < wy) pos.y = wy;

    PadImVec2 piv = {0.0f, 0.0f};
    PadImVec2 size = {win_w, win_h};
    p_igSetNextWindowPos(pos, IMGUI_COND_APPEARING, piv);
    p_igSetNextWindowSize(size, IMGUI_COND_APPEARING);
    if (g_focus_req > 0) {
        p_igSetNextWindowFocus();
    }

    if (!p_igBegin("Rise Aim - 手柄设置 (Rise HBG)", &g_win_open, IMGUI_WIN_NOCOLLAPSE)) {
        p_igEnd();
        return;
    }

    if (p_igGetCurrentWindow) {
        void *w = p_igGetCurrentWindow();
        if (w) {
            if (g_focus_req > 0) {
                if (p_igBringWindowToDisplayFront) p_igBringWindowToDisplayFront(w);
                if (p_igBringWindowToFocusFront) p_igBringWindowToFocusFront(w);
            }
            PadImVec2 cur_p;
            memcpy(&cur_p, (const unsigned char *)w + IMGUI_WINDOW_POS_OFFSET, sizeof cur_p);
            g_cur_pos_x = (int)(cur_p.x + (cur_p.x >= 0.0f ? 0.5f : -0.5f));
            g_cur_pos_y = (int)(cur_p.y + (cur_p.y >= 0.0f ? 0.5f : -0.5f));
            g_has_cur_pos = 1;
            if (!g_open_logged) {
                g_open_logged = 1;
                riseaim_log("[riseaim/padmenu] visible pos=(%d,%d) size=(%d,%d) focus_front=%d\n",
                            g_cur_pos_x, g_cur_pos_y, (int)win_w, (int)win_h, g_focus_req > 0 ? 1 : 0);
            }
            maybe_save_window_pos(0);
        }
    }
    if (g_focus_req > 0) g_focus_req--;

    draw_gamepad_contents(sc, "pad_binds_tbl");
    p_igEnd();
}

static void hooked_forge_imgui_run(void *cpu, int kind) {
    if (g_fir_tramp) g_fir_tramp(cpu, kind);
    if (!InterlockedCompareExchange(&g_menu_enabled, 0, 0)) return;

    if (kind == FORGE_IMGUI_RENDER || kind == FORGE_IMGUI_FREE_RENDER) {
        process_pending_capture();
        if (InterlockedCompareExchange(&g_cap_active, 0, 0) &&
            p_igIsKeyPressed && p_igIsKeyPressed(IMGUI_KEY_ESCAPE, false)) {
            cancel_capture();
            snprintf(g_ui_msg, sizeof g_ui_msg, "已取消改键 / Cancelled");
            g_ui_msg_err = 0;
        }
    }

    if (kind == FORGE_IMGUI_RENDER) {
        float sc = current_ui_scale_ex(NULL, NULL, NULL, NULL);
        bool open = true;
        if (p_igCollapsingHeader) {
            open = p_igCollapsingHeader("Rise Aim - 崛起重弩手柄设置 (v1.1.2)", IMGUI_TREENODE_DEFAULT_OPEN);
        } else {
            p_igText("Rise Aim v1.1.2 - 重弩手柄键位设置");
        }
        if (open) {
            PadImVec2 bsz = {200.0f * sc, 0.0f};
            if (p_igButton("打开独立悬浮窗 / Open Window", bsz)) {
                g_win_open = true;
                g_focus_req = 2;
                g_open_logged = 0;
            }
            p_igSpacing();
            draw_gamepad_contents(sc, "pad_binds_embedded");
        }
        return;
    }

    if (kind == FORGE_IMGUI_FREE_RENDER && p_igFindWindowByName) {
        unsigned char *fw = (unsigned char *)p_igFindWindowByName("forge");
        int forge_active = (fw && *(const uint8_t *)(fw + IMGUI_WINDOW_ACTIVE_OFFSET) != 0) ? 1 : 0;
        if (forge_active && !g_prev_forge_active) {
            g_win_open = true;
            g_focus_req = 2;
            g_open_logged = 0;
        }
        if (!forge_active && g_prev_forge_active) {
            maybe_save_window_pos(1);
            cancel_capture();
        }
        g_prev_forge_active = forge_active;

        if (forge_active && g_win_open) {
            draw_gamepad_window();
        }
    }
}

static int hooked_forge_plugin_titles(const char **out, int max) {
    int n = g_fpt_tramp ? g_fpt_tramp(out, max) : 0;
    if (InterlockedCompareExchange(&g_menu_enabled, 0, 0) && out && n >= 0 && n < max) {
        out[n++] = "riseaim - 崛起重弩手感 v1.1.2  (手柄设置 → 左侧 Plugin UI)";
    }
    return n;
}

#if defined(_WIN64)
static const unsigned char k_fir_prologue[18] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x54,             // push r15, r14, r12
    0x56, 0x57, 0x53,                               // push rsi, rdi, rbx
    0x48, 0x83, 0xEC, 0x28,                         // sub rsp, 0x28
    0x89, 0xD6,                                     // mov esi, edx
    0x48, 0x89, 0xCF                                // mov rdi, rcx
};

static const unsigned char k_fpt_head0[5] = {0x56, 0x57, 0x4C, 0x63, 0x05};
static const unsigned char k_fpt_head9[7] = {0x4D, 0x85, 0xC0, 0x41, 0x0F, 0x9E, 0xC1};

static void make_jmp(unsigned char *dst, const void *to) {
    dst[0] = 0xFF; dst[1] = 0x25; dst[2] = dst[3] = dst[4] = dst[5] = 0;
    memcpy(dst + 6, &to, 8);
}

static int swap16(unsigned char *at, const unsigned char *expect, const unsigned char *repl) {
    unsigned long long lo = 0, hi = 0, nlo = 0, nhi = 0;
    memcpy(&lo, expect, 8);
    memcpy(&hi, expect + 8, 8);
    memcpy(&nlo, repl, 8);
    memcpy(&nhi, repl + 8, 8);
    unsigned char ok;
    __asm__ __volatile__(
        "lock cmpxchg16b %1\n\t"
        "sete %0"
        : "=q"(ok), "+m"(*(volatile unsigned char(*)[16])at), "+a"(lo), "+d"(hi)
        : "b"(nlo), "c"(nhi)
        : "cc", "memory");
    return ok;
}

static int resolve_cimgui_symbols(HMODULE exe) {
    p_igBegin = (fn_igBegin)GetProcAddress(exe, "igBegin");
    p_igEnd = (fn_igEnd)GetProcAddress(exe, "igEnd");
    p_igSetNextWindowPos = (fn_igSetNextWindowPos)GetProcAddress(exe, "igSetNextWindowPos");
    p_igSetNextWindowSize = (fn_igSetNextWindowSize)GetProcAddress(exe, "igSetNextWindowSize");
    p_igSetNextWindowFocus = (fn_igSetNextWindowFocus)GetProcAddress(exe, "igSetNextWindowFocus");
    p_igText = (fn_igText)GetProcAddress(exe, "igText");
    p_igTextColored = (fn_igTextColored)GetProcAddress(exe, "igTextColored");
    p_igTextWrapped = (fn_igTextWrapped)GetProcAddress(exe, "igTextWrapped");
    p_igSeparator = (fn_igSeparator)GetProcAddress(exe, "igSeparator");
    p_igSeparatorText = (fn_igSeparatorText)GetProcAddress(exe, "igSeparatorText");
    p_igSameLine = (fn_igSameLine)GetProcAddress(exe, "igSameLine");
    p_igSpacing = (fn_igSpacing)GetProcAddress(exe, "igSpacing");
    p_igButton = (fn_igButton)GetProcAddress(exe, "igButton");
    p_igSmallButton = (fn_igSmallButton)GetProcAddress(exe, "igSmallButton");
    p_igPushID_Int = (fn_igPushID_Int)GetProcAddress(exe, "igPushID_Int");
    p_igPopID = (fn_igPopID)GetProcAddress(exe, "igPopID");
    p_igBeginTable = (fn_igBeginTable)GetProcAddress(exe, "igBeginTable");
    p_igEndTable = (fn_igEndTable)GetProcAddress(exe, "igEndTable");
    p_igTableSetupColumn = (fn_igTableSetupColumn)GetProcAddress(exe, "igTableSetupColumn");
    p_igTableHeadersRow = (fn_igTableHeadersRow)GetProcAddress(exe, "igTableHeadersRow");
    p_igTableNextRow = (fn_igTableNextRow)GetProcAddress(exe, "igTableNextRow");
    p_igTableSetColumnIndex = (fn_igTableSetColumnIndex)GetProcAddress(exe, "igTableSetColumnIndex");
    p_igAlignTextToFramePadding = (fn_igAlignTextToFramePadding)GetProcAddress(exe, "igAlignTextToFramePadding");
    p_igIsKeyPressed = (fn_igIsKeyPressed_Bool)GetProcAddress(exe, "igIsKeyPressed_Bool");
    p_igFindWindowByName = (fn_igFindWindowByName)GetProcAddress(exe, "igFindWindowByName");
    p_igGetCurrentWindow = (fn_igGetCurrentWindow)GetProcAddress(exe, "igGetCurrentWindow");
    p_igBringWindowToFocusFront = (fn_igBringWindowToFocusFront)GetProcAddress(exe, "igBringWindowToFocusFront");
    p_igBringWindowToDisplayFront = (fn_igBringWindowToDisplayFront)GetProcAddress(exe, "igBringWindowToDisplayFront");
    p_igCollapsingHeader = (fn_igCollapsingHeader_TreeNodeFlags)GetProcAddress(exe, "igCollapsingHeader_TreeNodeFlags");
    p_igGetMainViewport = (fn_igGetMainViewport)GetProcAddress(exe, "igGetMainViewport");
    p_igPushStyleVar_Vec2 = (fn_igPushStyleVar_Vec2)GetProcAddress(exe, "igPushStyleVar_Vec2");
    p_igPopStyleVar = (fn_igPopStyleVar)GetProcAddress(exe, "igPopStyleVar");

    return p_igBegin && p_igEnd && p_igSetNextWindowPos && p_igSetNextWindowSize &&
           p_igSetNextWindowFocus && p_igText && p_igTextColored && p_igSeparator &&
           p_igSameLine && p_igSpacing && p_igButton && p_igSmallButton &&
           p_igPushID_Int && p_igPopID && p_igBeginTable && p_igEndTable &&
           p_igTableSetupColumn && p_igTableHeadersRow && p_igTableNextRow &&
           p_igTableSetColumnIndex && p_igAlignTextToFramePadding &&
           p_igFindWindowByName;
}

static int install_fir_hook(HMODULE exe) {
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "forge_imgui_run");
    if (!target || ((uintptr_t)target & 15) != 0 ||
        memcmp(target, k_fir_prologue, sizeof k_fir_prologue) != 0) {
        riseaim_log("[riseaim/padmenu] skip forge_imgui_run: missing or prologue differs\n");
        return 0;
    }
    unsigned char *tramp = (unsigned char *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return 0;
    memcpy(tramp, k_fir_prologue, sizeof k_fir_prologue);
    make_jmp(tramp + sizeof k_fir_prologue, target + sizeof k_fir_prologue);

    unsigned char patch[16];
    make_jmp(patch, (const void *)hooked_forge_imgui_run);
    patch[14] = patch[15] = 0x90;

    DWORD old = 0, ignore;
    if (!VirtualProtect(target, 16, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return 0;
    }
    g_fir_tramp = (fn_forge_imgui_run)(void *)tramp;
    g_fir_target = target;
    memcpy(g_fir_saved, target, 16);
    int ok = swap16(target, g_fir_saved, patch);
    VirtualProtect(target, 16, old, &ignore);
    if (!ok) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        g_fir_target = NULL;
        return 0;
    }
    FlushInstructionCache(GetCurrentProcess(), target, 16);
    InterlockedExchange(&g_fir_installed, 1);
    return 1;
}

static int install_fpt_hook(HMODULE exe) {
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "forge_plugin_titles");
    if (!target || ((uintptr_t)target & 15) != 0 ||
        memcmp(target, k_fpt_head0, sizeof k_fpt_head0) != 0 ||
        memcmp(target + 9, k_fpt_head9, sizeof k_fpt_head9) != 0) {
        riseaim_log("[riseaim/padmenu] skip forge_plugin_titles: missing or prologue differs\n");
        return 0;
    }
    int32_t disp32 = 0;
    memcpy(&disp32, target + 5, 4);
    uintptr_t abs_nplugins = (uintptr_t)(target + 9) + (intptr_t)disp32;

    unsigned char *tramp = (unsigned char *)VirtualAlloc(NULL, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!tramp) return 0;
    size_t p = 0;
    tramp[p++] = 0x56; tramp[p++] = 0x57;                      // push rsi; push rdi
    tramp[p++] = 0x49; tramp[p++] = 0xB8;                      // movabs <abs_nplugins>, %r8
    memcpy(tramp + p, &abs_nplugins, 8); p += 8;
    tramp[p++] = 0x4D; tramp[p++] = 0x63; tramp[p++] = 0x00;   // movslq (%r8), %r8
    memcpy(tramp + p, k_fpt_head9, sizeof k_fpt_head9); p += sizeof k_fpt_head9;
    make_jmp(tramp + p, target + 16);

    unsigned char patch[16];
    make_jmp(patch, (const void *)hooked_forge_plugin_titles);
    patch[14] = patch[15] = 0x90;

    DWORD old = 0, ignore;
    if (!VirtualProtect(target, 16, PAGE_EXECUTE_READWRITE, &old)) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        return 0;
    }
    g_fpt_tramp = (fn_forge_plugin_titles)(void *)tramp;
    g_fpt_target = target;
    memcpy(g_fpt_saved, target, 16);
    int ok = swap16(target, g_fpt_saved, patch);
    VirtualProtect(target, 16, old, &ignore);
    if (!ok) {
        VirtualFree(tramp, 0, MEM_RELEASE);
        g_fpt_target = NULL;
        return 0;
    }
    FlushInstructionCache(GetCurrentProcess(), target, 16);
    InterlockedExchange(&g_fpt_installed, 1);
    return 1;
}
#endif

void pad_menu_start(int enabled) {
    if (!enabled) {
        InterlockedExchange(&g_menu_enabled, 0);
        riseaim_log("[riseaim/padmenu] ProbeOnly=1, menu disabled\n");
        return;
    }
#if defined(_WIN64)
    HMODULE exe = GetModuleHandleA(NULL);
    if (!resolve_cimgui_symbols(exe)) {
        riseaim_log("[riseaim/padmenu] skip: required cimgui exports missing\n");
        return;
    }
    int fir = install_fir_hook(exe);
    int fpt = install_fpt_hook(exe);
    if (!fir) {
        riseaim_log("[riseaim/padmenu] skip: forge_imgui_run hook failed (INI hot-reload still active)\n");
        return;
    }
    InterlockedExchange(&g_menu_enabled, 1);
    riseaim_log("[riseaim/padmenu] installed forge_imgui_run=%d forge_plugin_titles=%d (Insert or Settings->Mods->Forge)\n",
                fir, fpt);
#else
    (void)enabled;
#endif
}

void pad_menu_stop(void) {
    InterlockedExchange(&g_menu_enabled, 0);
    cancel_capture();
#if defined(_WIN64)
    if (InterlockedCompareExchange(&g_fir_installed, 0, 0) && g_fir_target) {
        unsigned char patch[16];
        make_jmp(patch, (const void *)hooked_forge_imgui_run);
        patch[14] = patch[15] = 0x90;
        DWORD old = 0, ignore;
        if (VirtualProtect(g_fir_target, 16, PAGE_EXECUTE_READWRITE, &old)) {
            swap16(g_fir_target, patch, g_fir_saved);
            VirtualProtect(g_fir_target, 16, old, &ignore);
            FlushInstructionCache(GetCurrentProcess(), g_fir_target, 16);
        }
        InterlockedExchange(&g_fir_installed, 0);
    }
    if (InterlockedCompareExchange(&g_fpt_installed, 0, 0) && g_fpt_target) {
        unsigned char patch[16];
        make_jmp(patch, (const void *)hooked_forge_plugin_titles);
        patch[14] = patch[15] = 0x90;
        DWORD old = 0, ignore;
        if (VirtualProtect(g_fpt_target, 16, PAGE_EXECUTE_READWRITE, &old)) {
            swap16(g_fpt_target, patch, g_fpt_saved);
            VirtualProtect(g_fpt_target, 16, old, &ignore);
            FlushInstructionCache(GetCurrentProcess(), g_fpt_target, 16);
        }
        InterlockedExchange(&g_fpt_installed, 0);
    }
    Sleep(30);
#endif
}
