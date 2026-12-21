#include "version.h"
#include "pad_menu.h"
#include "pad_config.h"
#include "sym_resolve.h"

#include <windows.h>
#include <math.h>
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
#define IMGUI_STYLEVAR_ITEM_SPACE  14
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
typedef bool  (*fn_igSliderFloat)(const char *label, float *v, float v_min, float v_max, const char *format, int flags);
typedef void  (*fn_igSetNextItemWidth)(float item_width);
typedef bool  (*fn_igBeginCombo)(const char *label, const char *preview_value, int flags);
typedef void  (*fn_igEndCombo)(void);
typedef bool  (*fn_igSelectable_Bool)(const char *label, bool selected, int flags, PadImVec2 size);
typedef void *(*fn_igGetFont)(void);
typedef bool  (*fn_ImFont_IsGlyphInFont)(void *self, unsigned short c);
typedef void  (*fn_ImFont_AddRemapChar)(void *self, unsigned short from_codepoint, unsigned short to_codepoint);

static fn_igBegin p_igBegin;
static fn_igEnd p_igEnd;
static fn_igSetNextWindowPos p_igSetNextWindowPos;
static fn_igSetNextWindowSize p_igSetNextWindowSize;
static fn_igSetNextWindowFocus p_igSetNextWindowFocus;
static fn_igText p_igText;
static fn_igTextColored p_igTextColored;
static fn_igSeparator p_igSeparator;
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
static fn_igSliderFloat p_igSliderFloat;
static fn_igSetNextItemWidth p_igSetNextItemWidth;
static fn_igBeginCombo p_igBeginCombo;
static fn_igEndCombo p_igEndCombo;
static fn_igSelectable_Bool p_igSelectable_Bool;
static fn_igGetFont p_igGetFont;
static fn_ImFont_IsGlyphInFont p_ImFont_IsGlyphInFont;
static fn_ImFont_AddRemapChar p_ImFont_AddRemapChar;
static void *g_remapped_font;

typedef void (*fn_forge_imgui_run)(void *cpu, int kind);
typedef int  (*fn_forge_plugin_titles)(const char **out, int max);

static fn_forge_imgui_run g_fir_tramp;
static SymX64Detour g_fir_detour;

static fn_forge_plugin_titles g_fpt_tramp;
static SymX64Detour g_fpt_detour;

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
static int g_has_spawn_pos = 0;
static int g_spawn_pos_x = 0;
static int g_spawn_pos_y = 0;
static int g_last_saved_x = 0;
static int g_last_saved_y = 0;
static int g_has_saved_pos = 0;
static uint64_t g_last_pos_save_ms = 0;
static int g_sens_dirty = 0;
static uint64_t g_last_sens_save_ms = 0;
static char g_ui_msg[256];
static int g_ui_msg_err = 0;

static uint64_t g_last_layout_poll_ms = 0;

/* Test-only SDL3 virtual joystick harness (strictly inert unless MHGU_RISEAIM_TEST_CMD is set) */
typedef struct TestVJoyDesc {
    uint32_t version;
    uint16_t type;
    uint16_t padding;
    uint16_t vendor_id;
    uint16_t product_id;
    uint16_t naxes;
    uint16_t nbuttons;
    uint16_t nballs;
    uint16_t nhats;
    uint16_t ntouchpads;
    uint16_t nsensors;
    uint16_t padding2[2];
    uint32_t button_mask;
    uint32_t axis_mask;
    const char *name;
    void *touchpads;
    void *sensors;
    void *userdata;
    void *Update;
    void *SetPlayerIndex;
    void *Rumble;
    void *RumbleTriggers;
    void *SetLED;
    void *SendEffect;
    void *SetSensorsEnabled;
    void *Cleanup;
} TestVJoyDesc;
_Static_assert(sizeof(TestVJoyDesc) == 136, "SDL_VirtualJoystickDesc size mismatch");

static uint32_t g_test_vpad_jid = 0;
static void *g_test_vpad_joy = NULL;
static int g_test_chord_phase = 0;
static int g_test_chord_mod = 0;
static int g_test_chord_btn = 0;
static int g_test_chord_ticks = 0;
static int g_test_seq_kind = 0; /* 1=btn_timed, 2=combo_timed */
static int g_test_seq_btn1 = 0;
static int g_test_seq_btn2 = 0;
static uint64_t g_test_seq_start_ms = 0;
static uint64_t g_test_seq_t1_ms = 0;
static uint64_t g_test_seq_t2_ms = 0;
static int g_test_seq_btn2_down = 0;

static void test_vpad_detach(void) {
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (!sdl) return;
    typedef void (*fn_close_joy)(void *);
    typedef bool (*fn_detach_vjoy)(uint32_t);
    fn_close_joy p_close = (fn_close_joy)GetProcAddress(sdl, "SDL_CloseJoystick");
    fn_detach_vjoy p_detach = (fn_detach_vjoy)GetProcAddress(sdl, "SDL_DetachVirtualJoystick");
    if (g_test_vpad_joy && p_close) {
        p_close(g_test_vpad_joy);
        g_test_vpad_joy = NULL;
    }
    if (g_test_vpad_jid && p_detach) {
        p_detach(g_test_vpad_jid);
        g_test_vpad_jid = 0;
    }
}

static void test_vpad_attach(uint16_t vid, uint16_t pid, const char *name) {
    test_vpad_detach();
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (!sdl) return;
    typedef uint32_t (*fn_attach_vjoy)(const TestVJoyDesc *);
    typedef void *(*fn_open_joy)(uint32_t);
    fn_attach_vjoy p_attach = (fn_attach_vjoy)GetProcAddress(sdl, "SDL_AttachVirtualJoystick");
    fn_open_joy p_open = (fn_open_joy)GetProcAddress(sdl, "SDL_OpenJoystick");
    if (!p_attach) return;
    TestVJoyDesc d;
    memset(&d, 0, sizeof d);
    d.version = (uint32_t)sizeof d;
    d.type = 1; /* SDL_JOYSTICK_TYPE_GAMEPAD */
    d.vendor_id = vid;
    d.product_id = pid;
    d.naxes = 6;
    d.nbuttons = 21;
    d.name = name;
    uint32_t jid = p_attach(&d);
    if (jid) {
        g_test_vpad_jid = jid;
        if (p_open) g_test_vpad_joy = p_open(jid);
        riseaim_log("[riseaim/test] vpad attached jid=%u name=\"%s\" vid=%04X pid=%04X\n",
                    (unsigned)jid, name, (unsigned)vid, (unsigned)pid);
    }
}

static void test_vpad_tick_chord(void) {
    if (!g_test_chord_phase || !g_test_vpad_joy) return;
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (!sdl) return;
    typedef bool (*fn_set_vbtn)(void *, int, bool);
    fn_set_vbtn p_set = (fn_set_vbtn)GetProcAddress(sdl, "SDL_SetJoystickVirtualButton");
    if (!p_set) {
        g_test_chord_phase = 0;
        return;
    }
    g_test_chord_ticks++;
    if (g_test_chord_phase == 1) {
        p_set(g_test_vpad_joy, g_test_chord_mod, true);
        if (g_test_chord_ticks >= 4) {
            g_test_chord_phase = 2;
            g_test_chord_ticks = 0;
        }
    } else if (g_test_chord_phase == 2) {
        p_set(g_test_vpad_joy, g_test_chord_mod, true);
        p_set(g_test_vpad_joy, g_test_chord_btn, true);
        if (g_test_chord_ticks >= 6) {
            g_test_chord_phase = 3;
            g_test_chord_ticks = 0;
        }
    } else {
        p_set(g_test_vpad_joy, g_test_chord_btn, false);
        p_set(g_test_vpad_joy, g_test_chord_mod, false);
        g_test_chord_phase = 0;
        g_test_chord_ticks = 0;
    }
}

static void test_vpad_set_btn(int btn, bool down) {
    if (!g_test_vpad_joy) return;
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (!sdl) return;
    typedef bool (*fn_set_vbtn)(void *, int, bool);
    fn_set_vbtn p_set = (fn_set_vbtn)GetProcAddress(sdl, "SDL_SetJoystickVirtualButton");
    if (p_set) p_set(g_test_vpad_joy, btn, down);
}

static void test_vpad_set_axis(int axis, int16_t val) {
    if (!g_test_vpad_joy) return;
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (!sdl) return;
    typedef bool (*fn_set_vaxis)(void *, int, int16_t);
    fn_set_vaxis p_set = (fn_set_vaxis)GetProcAddress(sdl, "SDL_SetJoystickVirtualAxis");
    if (p_set) p_set(g_test_vpad_joy, axis, val);
}

static void test_vpad_tick_timed(void) {
    if (!g_test_seq_kind || !g_test_vpad_joy) return;
    uint64_t elapsed = GetTickCount64() - g_test_seq_start_ms;
    if (g_test_seq_kind == 1) {
        if (elapsed >= g_test_seq_t1_ms) {
            test_vpad_set_btn(g_test_seq_btn1, false);
            g_test_seq_kind = 0;
        }
    } else if (g_test_seq_kind == 2) {
        if (!g_test_seq_btn2_down && elapsed >= g_test_seq_t1_ms) {
            test_vpad_set_btn(g_test_seq_btn2, true);
            g_test_seq_btn2_down = 1;
        }
        if (elapsed >= g_test_seq_t2_ms) {
            test_vpad_set_btn(g_test_seq_btn2, false);
            test_vpad_set_btn(g_test_seq_btn1, false);
            g_test_seq_kind = 0;
            g_test_seq_btn2_down = 0;
        }
    }
}

static void test_vpad_start_btn_timed(int btn, uint64_t hold_ms) {
    g_test_chord_phase = 0;
    g_test_seq_kind = 1;
    g_test_seq_btn1 = btn;
    g_test_seq_btn2 = 0;
    g_test_seq_btn2_down = 0;
    g_test_seq_start_ms = GetTickCount64();
    g_test_seq_t1_ms = hold_ms;
    g_test_seq_t2_ms = hold_ms;
    test_vpad_set_btn(btn, true);
}

static void test_vpad_start_combo_timed(int mod_btn, int sec_btn,
                                        uint64_t press2_ms, uint64_t release_ms) {
    g_test_chord_phase = 0;
    g_test_seq_kind = 2;
    g_test_seq_btn1 = mod_btn;
    g_test_seq_btn2 = sec_btn;
    g_test_seq_btn2_down = 0;
    g_test_seq_start_ms = GetTickCount64();
    g_test_seq_t1_ms = press2_ms;
    g_test_seq_t2_ms = release_ms;
    test_vpad_set_btn(mod_btn, true);
}

static char g_test_cmd_path[MAX_PATH];
static int g_test_cmd_inited;

static int consume_test_menu_cmd(void) {
    if (!g_test_cmd_inited) {
        g_test_cmd_inited = 1;
        DWORD n = GetEnvironmentVariableA("MHGU_RISEAIM_TEST_CMD", g_test_cmd_path, sizeof g_test_cmd_path);
        if (!n || n >= sizeof g_test_cmd_path) g_test_cmd_path[0] = '\0';
    }
    if (!g_test_cmd_path[0]) return 0;
    FILE *f = fopen(g_test_cmd_path, "rb");
    if (!f) return 0;
    char buf[64] = "";
    size_t got = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[got] = '\0';
    if (!got) return 0;
    /* Clear file before executing so command runs once */
    FILE *wf = fopen(g_test_cmd_path, "wb");
    if (wf) fclose(wf);
    if (strncmp(buf, "reset", 5) == 0) return 1;
    if (strncmp(buf, "delete", 6) == 0) return 2;
    if (strncmp(buf, "diag", 4) == 0) return 3;
    if (strncmp(buf, "reload", 6) == 0) return 4;
    if (strncmp(buf, "layout_auto", 11) == 0) return 10;
    if (strncmp(buf, "layout_xbox", 11) == 0) return 11;
    if (strncmp(buf, "layout_switch", 13) == 0) return 12;
    if (strncmp(buf, "layout_ps4", 10) == 0) return 13;
    if (strncmp(buf, "redetect", 8) == 0) return 14;
    if (strncmp(buf, "vpad_xbox", 9) == 0) return 20;
    if (strncmp(buf, "vpad_switch", 11) == 0) return 21;
    if (strncmp(buf, "vpad_ps4", 8) == 0) return 22;
    if (strncmp(buf, "vpad_none", 9) == 0) return 23;
    if (strncmp(buf, "vpad_chord_lb_x", 15) == 0) return 24;
    if (strncmp(buf, "vpad_chord_rb_x", 15) == 0) return 25;
    if (strncmp(buf, "vpad_chord_rb_y", 15) == 0) return 26;
    if (strncmp(buf, "vpad_chord_rb_b", 15) == 0) return 27;
    if (strncmp(buf, "vpad_rb_down", 12) == 0) return 30;
    if (strncmp(buf, "vpad_rb_up", 10) == 0) return 31;
    if (strncmp(buf, "vpad_lt_down", 12) == 0) return 32;
    if (strncmp(buf, "vpad_lt_up", 10) == 0) return 33;
    if (strncmp(buf, "vpad_rt_down", 12) == 0) return 34;
    if (strncmp(buf, "vpad_rt_up", 10) == 0) return 35;
    if (strncmp(buf, "vpad_lstick_up", 14) == 0) return 36;
    if (strncmp(buf, "vpad_lstick_zero", 16) == 0) return 37;
    if (strncmp(buf, "vpad_lb_tap_80", 14) == 0) return 40;
    if (strncmp(buf, "vpad_lb_hold_260", 16) == 0) return 41;
    if (strncmp(buf, "vpad_lb_combo_fast_y", 20) == 0) return 42;
    if (strncmp(buf, "vpad_lb_combo_fast_a", 20) == 0) return 43;
    if (strncmp(buf, "vpad_lb_combo_fast_b", 20) == 0) return 44;
    if (strncmp(buf, "vpad_r3_tap", 11) == 0) return 45;
    if (strncmp(buf, "vpad_rstick_right", 17) == 0) return 46;
    if (strncmp(buf, "vpad_rstick_zero", 16) == 0) return 47;
    if (strncmp(buf, "vpad_b_tap", 10) == 0) return 48;
    return 0;
}

static int g_pending_menu_test_cmd = 0;

static void pump_bg_test_cmd(void) {
    test_vpad_tick_chord();
    test_vpad_tick_timed();
    int cmd = consume_test_menu_cmd();
    if (!cmd) return;
    if (cmd == 10) {
        pad_config_set_layout(PAD_LAYOUT_AUTO, NULL, 0);
    } else if (cmd == 11) {
        pad_config_set_layout(PAD_LAYOUT_XBOX, NULL, 0);
    } else if (cmd == 12) {
        pad_config_set_layout(PAD_LAYOUT_SWITCH, NULL, 0);
    } else if (cmd == 13) {
        pad_config_set_layout(PAD_LAYOUT_PS4, NULL, 0);
    } else if (cmd == 14) {
        pad_layout_poll_sdl(1);
    } else if (cmd == 20) {
        test_vpad_attach(0x045Eu, 0x02EAu, "Xbox Wireless Controller");
    } else if (cmd == 21) {
        test_vpad_attach(0x057Eu, 0x2009u, "Nintendo Switch Pro Controller");
    } else if (cmd == 22) {
        test_vpad_attach(0x054Cu, 0x09CCu, "PS4 Controller");
    } else if (cmd == 23) {
        test_vpad_detach();
    } else if (cmd == 24) {
        g_test_chord_mod = 9;  /* SDL_GAMEPAD_BUTTON_LEFT_SHOULDER */
        g_test_chord_btn = 2;  /* SDL_GAMEPAD_BUTTON_WEST */
        g_test_chord_phase = 1;
        g_test_chord_ticks = 0;
    } else if (cmd == 25) {
        g_test_chord_mod = 10; /* SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER */
        g_test_chord_btn = 2;  /* SDL_GAMEPAD_BUTTON_WEST */
        g_test_chord_phase = 1;
        g_test_chord_ticks = 0;
    } else if (cmd == 26) {
        g_test_chord_mod = 10; /* SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER */
        g_test_chord_btn = 3;  /* SDL_GAMEPAD_BUTTON_NORTH */
        g_test_chord_phase = 1;
        g_test_chord_ticks = 0;
    } else if (cmd == 27) {
        g_test_chord_mod = 10; /* SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER */
        g_test_chord_btn = 1;  /* SDL_GAMEPAD_BUTTON_EAST */
        g_test_chord_phase = 1;
        g_test_chord_ticks = 0;
    } else if (cmd == 30) {
        test_vpad_set_btn(10, true);
    } else if (cmd == 31) {
        test_vpad_set_btn(10, false);
    } else if (cmd == 32) {
        test_vpad_set_axis(4, 30000);
    } else if (cmd == 33) {
        test_vpad_set_axis(4, -32768);
    } else if (cmd == 34) {
        test_vpad_set_axis(5, 30000);
    } else if (cmd == 35) {
        test_vpad_set_axis(5, -32768);
    } else if (cmd == 36) {
        test_vpad_set_axis(1, -30000);
    } else if (cmd == 37) {
        test_vpad_set_axis(1, 0);
    } else if (cmd == 40) {
        test_vpad_start_btn_timed(9, 80ull);
    } else if (cmd == 41) {
        test_vpad_start_btn_timed(9, 260ull);
    } else if (cmd == 42) {
        test_vpad_start_combo_timed(9, 3, 35ull, 95ull);
    } else if (cmd == 43) {
        test_vpad_start_combo_timed(9, 0, 35ull, 95ull);
    } else if (cmd == 44) {
        test_vpad_start_combo_timed(9, 1, 35ull, 95ull);
    } else if (cmd == 45) {
        test_vpad_start_btn_timed(8, 80ull);
    } else if (cmd == 46) {
        test_vpad_set_axis(2, 26000);
    } else if (cmd == 47) {
        test_vpad_set_axis(2, 0);
    } else if (cmd == 48) {
        test_vpad_start_btn_timed(1, 80ull);
    } else {
        g_pending_menu_test_cmd = cmd;
    }
}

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

static volatile LONG g_cap_has_pending_atomic;

void pad_menu_feed_capture(int pad_btn) {
    if (pad_btn <= PAD_BTN_NONE || pad_btn >= PAD_BTN_PHYS_COUNT) return;
    AcquireSRWLockExclusive(&g_cap_lock);
    if (InterlockedCompareExchange(&g_cap_active, 0, 0)) {
        g_cap_pending_btn = pad_btn;
        g_cap_pending_mod = 0;
        g_cap_first_btn = 0;
        g_cap_has_pending = 1;
        InterlockedExchange(&g_cap_has_pending_atomic, 1);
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
            InterlockedExchange(&g_cap_has_pending_atomic, 1);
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
                InterlockedExchange(&g_cap_has_pending_atomic, 1);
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
            InterlockedExchange(&g_cap_has_pending_atomic, 1);
            InterlockedExchange(&g_cap_active, 0);
        } else if (((raw_mask >> g_cap_first_btn) & 1u) == 0u) {
            g_cap_pending_btn = g_cap_first_btn;
            g_cap_pending_mod = 0;
            g_cap_first_btn = 0;
            g_cap_has_pending = 1;
            InterlockedExchange(&g_cap_has_pending_atomic, 1);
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
    InterlockedExchange(&g_cap_has_pending_atomic, 0);
    InterlockedExchange(&g_cap_active, 1);
    ReleaseSRWLockExclusive(&g_cap_lock);
}

static void cancel_capture(void) {
    AcquireSRWLockExclusive(&g_cap_lock);
    g_cap_action = -1;
    g_cap_first_btn = 0;
    g_cap_has_pending = 0;
    g_cap_pending_mod = 0;
    InterlockedExchange(&g_cap_has_pending_atomic, 0);
    InterlockedExchange(&g_cap_active, 0);
    ReleaseSRWLockExclusive(&g_cap_lock);
}

static void process_pending_capture(void) {
    if (!InterlockedCompareExchange(&g_cap_has_pending_atomic, 0, 0)) return;
    int has = 0, act = -1, slot = 0, btn = 0, mod = 0;
    AcquireSRWLockExclusive(&g_cap_lock);
    if (g_cap_has_pending) {
        has = 1;
        act = g_cap_action;
        slot = g_cap_slot;
        btn = g_cap_pending_btn;
        mod = g_cap_pending_mod;
        g_cap_has_pending = 0;
        InterlockedExchange(&g_cap_has_pending_atomic, 0);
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
                 pad_action_ini_key(act), pad_button_label(nb, pad_effective_layout(cfg)));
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

static void draw_sens_row(float sc, const char *label, const char *id_suffix,
                          PadSensKind kind, float cur_val) {
    p_igAlignTextToFramePadding();
    p_igText("%s", label);
    p_igSameLine(200.0f * sc, 6.0f * sc);

    char btn_dec[24], btn_inc[24], sl_id[24];
    snprintf(btn_dec, sizeof btn_dec, "<##dec_%s", id_suffix);
    snprintf(btn_inc, sizeof btn_inc, ">##inc_%s", id_suffix);
    snprintf(sl_id, sizeof sl_id, "##sl_%s", id_suffix);

    int changed = 0;
    float nv = cur_val;
    if (p_igSmallButton(btn_dec)) {
        nv = pad_sens_clamp(cur_val - PAD_SENS_STEP);
        changed = 1;
    }
    p_igSameLine(0.0f, 4.0f * sc);
    if (p_igSliderFloat) {
        if (p_igSetNextItemWidth) p_igSetNextItemWidth(170.0f * sc);
        float tmp = cur_val;
        if (p_igSliderFloat(sl_id, &tmp, PAD_SENS_MIN, PAD_SENS_MAX, "%.2f", 0)) {
            nv = pad_sens_clamp(tmp);
            if (fabsf(nv - cur_val) >= 0.004f) changed = 2;
        }
    } else {
        p_igText("%.2f", (double)cur_val);
    }
    p_igSameLine(0.0f, 4.0f * sc);
    if (p_igSmallButton(btn_inc)) {
        nv = pad_sens_clamp(cur_val + PAD_SENS_STEP);
        changed = 1;
    }

    if (changed) {
        uint64_t now = GetTickCount64();
        int flush_now = (changed == 1) || (!g_last_sens_save_ms || now - g_last_sens_save_ms >= 200ull);
        pad_config_set_sens(kind, nv, flush_now, NULL, 0);
        if (flush_now) {
            g_sens_dirty = 0;
            g_last_sens_save_ms = now;
        } else {
            g_sens_dirty = 1;
        }
        snprintf(g_ui_msg, sizeof g_ui_msg, "已即时生效: %s = %.2f", label, (double)nv);
        g_ui_msg_err = 0;
    }
}

static void ensure_font_symbol_remaps(void) {
    if (!p_igGetFont || !p_ImFont_IsGlyphInFont || !p_ImFont_AddRemapChar) return;
    void *font = p_igGetFont();
    if (!font || font == g_remapped_font) return;
    /* Stock mhgurecomp-cjk.otf has ○□△−╳▼ but omits ✕(U+2715) and ▾(U+25BE).
     * Remap missing symbols to crisp geometric equivalents before first draw so zero '?' appear. */
    if (!p_ImFont_IsGlyphInFont(font, 0x2715u)) {
        if (p_ImFont_IsGlyphInFont(font, 0x2573u)) {
            p_ImFont_AddRemapChar(font, 0x2715u, 0x2573u); /* ╳ */
        } else {
            p_ImFont_AddRemapChar(font, 0x2715u, 0x00D7u); /* × */
        }
    }
    if (!p_ImFont_IsGlyphInFont(font, 0x25BEu) && p_ImFont_IsGlyphInFont(font, 0x25BCu)) {
        p_ImFont_AddRemapChar(font, 0x25BEu, 0x25BCu); /* ▼ */
    }
    g_remapped_font = font;
}

static void draw_layout_selector_row(float sc, const PadConfig *cfg, const RisePadDetectInfo *det) {
    PadImVec4 col_title = {0.45f, 0.85f, 1.0f, 1.0f};
    PadImVec4 col_ok    = {0.40f, 0.92f, 0.45f, 1.0f};
    PadImVec4 col_dim   = {0.72f, 0.78f, 0.86f, 1.0f};

    p_igAlignTextToFramePadding();
    p_igTextColored(col_title, "手柄类型");
    p_igSameLine(0.0f, 6.0f * sc);

    const char *preview = (cfg->layout_mode == PAD_LAYOUT_XBOX)   ? "Xbox\xe2\x96\xbe" :
                          (cfg->layout_mode == PAD_LAYOUT_SWITCH) ? "Switch Pro\xe2\x96\xbe" :
                          (cfg->layout_mode == PAD_LAYOUT_PS4)    ? "PS4\xe2\x96\xbe" :
                                                                    "自动\xe2\x96\xbe";
    static const PadLayout k_modes[4] = {
        PAD_LAYOUT_AUTO, PAD_LAYOUT_XBOX, PAD_LAYOUT_SWITCH, PAD_LAYOUT_PS4
    };
    static const char *const k_mode_labels[4] = {
        "自动 (Auto)",
        "Xbox (A/B/X/Y · LB/LT)",
        "Switch Pro (B/A/Y/X · L/ZL)",
        "PS4 (\xe2\x9c\x95/\xe2\x97\x8b/\xe2\x96\xa1/\xe2\x96\xb3 · L1/L2)"
    };

    if (p_igBeginCombo && p_igEndCombo && p_igSelectable_Bool) {
        if (p_igSetNextItemWidth) p_igSetNextItemWidth(116.0f * sc);
        if (p_igBeginCombo("##pad_layout", preview, 0)) {
            PadImVec2 zero = {0.0f, 0.0f};
            for (int i = 0; i < 4; i++) {
                bool sel = (cfg->layout_mode == k_modes[i]);
                if (p_igSelectable_Bool(k_mode_labels[i], sel, 0, zero)) {
                    char err[128] = "";
                    if (pad_config_set_layout(k_modes[i], err, sizeof err)) {
                        PadConfig latest;
                        pad_config_get(&latest);
                        snprintf(g_ui_msg, sizeof g_ui_msg, "%s", latest.status_msg);
                        g_ui_msg_err = 0;
                    }
                }
            }
            p_igEndCombo();
        }
    } else {
        char btn_lbl[48];
        snprintf(btn_lbl, sizeof btn_lbl, "%s##pad_layout_btn", preview);
        PadImVec2 bsz = {116.0f * sc, 0.0f};
        if (p_igButton(btn_lbl, bsz)) {
            PadLayout next = (PadLayout)(((int)cfg->layout_mode + 1) % 4);
            pad_config_set_layout(next, NULL, 0);
            PadConfig latest;
            pad_config_get(&latest);
            snprintf(g_ui_msg, sizeof g_ui_msg, "%s", latest.status_msg);
            g_ui_msg_err = 0;
        }
    }

    p_igSameLine(0.0f, 8.0f * sc);
    PadLayout eff = pad_effective_layout(cfg);
    if (det && det->connected) {
        const char *det_title = (strcmp(det->type_tag, "unknown") == 0)
                                ? "未知(默认Xbox)"
                                : pad_layout_ui_title(det->detected);
        const char *src_tag = (strcmp(det->src, "vid") == 0) ? "VID" :
                              (strcmp(det->src, "sdl") == 0) ? "SDL" : "Fallback";
        if (cfg->layout_mode == PAD_LAYOUT_AUTO) {
            p_igTextColored(col_ok, "当前识别：%s（%s VID %04X PID %04X）",
                            det_title, src_tag, (unsigned)det->vid, (unsigned)det->pid);
        } else {
            p_igTextColored(col_dim, "当前识别：%s（%s VID %04X PID %04X）· 手动：%s",
                            det_title, src_tag, (unsigned)det->vid, (unsigned)det->pid,
                            pad_layout_ui_title(eff));
        }
    } else if (cfg->layout_mode == PAD_LAYOUT_AUTO) {
        p_igTextColored(col_dim, "当前识别：未检测到手柄（默认 Xbox）");
    } else {
        p_igTextColored(col_ok, "当前识别：未检测到手柄 · 手动：%s", pad_layout_ui_title(eff));
    }

    p_igSameLine(0.0f, 8.0f * sc);
    if (p_igSmallButton("重新识别##redetect_pad")) {
        pad_layout_poll_sdl(1);
        RisePadDetectInfo fresh;
        pad_layout_get_detect(&fresh);
        if (fresh.connected) {
            snprintf(g_ui_msg, sizeof g_ui_msg, "已重新识别手柄: %s (VID %04X PID %04X)",
                     pad_layout_ui_title(fresh.detected), (unsigned)fresh.vid, (unsigned)fresh.pid);
        } else {
            snprintf(g_ui_msg, sizeof g_ui_msg, "未检测到已连接手柄，使用默认 Xbox 布局");
        }
        g_ui_msg_err = 0;
    }
}

static void draw_gamepad_contents(float sc, const char *table_id) {
    ensure_font_symbol_remaps();

    uint64_t now_ms = GetTickCount64();
    if (!g_last_layout_poll_ms || now_ms - g_last_layout_poll_ms >= 250ull) {
        g_last_layout_poll_ms = now_ms;
        pad_layout_poll_sdl(0);
    }

    PadConfig cfg;
    RiseGameOpts gopts;
    RiseOwnership own;
    RiseArtStatus art_st;
    RiseGateDiag gate_dg;
    RiseSensLive sens_live;
    RisePadDetectInfo pad_det;
    pad_config_get(&cfg);
    pad_gameopts_get(&gopts);
    pad_eval_ownership(&cfg, &gopts, &own, 0);
    pad_diag_get_art(&art_st);
    pad_diag_get_gate(&gate_dg);
    pad_diag_get_sens_live(&sens_live);
    pad_layout_get_detect(&pad_det);
    PadLayout eff_layout = pad_effective_layout(&cfg);

    if (g_sens_dirty) {
        if (!g_last_sens_save_ms || now_ms - g_last_sens_save_ms >= 250ull) {
            pad_config_flush_ini();
            g_sens_dirty = 0;
            g_last_sens_save_ms = now_ms;
        }
    }

    PadImVec4 col_title = {0.45f, 0.85f, 1.0f, 1.0f};
    PadImVec4 col_ok    = {0.40f, 0.92f, 0.45f, 1.0f};
    PadImVec4 col_warn  = {1.00f, 0.82f, 0.25f, 1.0f};
    PadImVec4 col_err   = {1.00f, 0.38f, 0.38f, 1.0f};
    PadImVec4 col_dim   = {0.72f, 0.78f, 0.86f, 1.0f};

    int pushed_outer = 0;
    if (p_igPushStyleVar_Vec2 && p_igPopStyleVar) {
        PadImVec2 ispace = {6.0f * sc, 2.5f * sc};
        p_igPushStyleVar_Vec2(IMGUI_STYLEVAR_ITEM_SPACE, ispace);
        pushed_outer = 1;
    }

    p_igTextColored(col_title, "崛起重弩手感 Mod " RISEAIM_VERSION " · 手柄自定义键位（接管制 · 仅任务内持重弩生效 · art_delivery=%s）",
                    art_st.delivery[0] ? art_st.delivery : "native");
    p_igTextColored(col_ok, "%s", own.taken_ui);
    p_igTextColored(col_title, "%s", own.native_kept_ui);
    p_igTextColored(col_dim, "%s", own.gameopt_ui);
    if (gate_dg.valid && (gate_dg.overlay || gate_dg.overlay_suppress_transitions > 0u)) {
        p_igTextColored(col_dim, "覆层提示: 打开 F1 (%s) 设置或 Insert 菜单时宿主暂置 suppress=1，关闭后恢复接管 (taken=14)",
                        pad_layout_menu_pair_label(eff_layout));
    }
    if (own.art_on_func_warn) {
        p_igTextColored(col_warn, "警告: %s", own.art_func_warn_ui);
    }
    if (art_st.valid && !art_st.any_equipped) {
        p_igTextColored(col_warn, "提示: 未检测到已装备的狩技（新角色默认未装备狩技，请先在道具箱装备后再测试）");
    }
    if (own.override_count > 0) {
        for (int a = 0; a < PAD_ACT_COUNT; a++) {
            if (own.action_override[a]) {
                p_igTextColored(col_warn, "覆盖提示 [%s]: %s",
                                pad_action_label((PadAction)a), own.action_note[a]);
            }
        }
    }
    p_igSeparator();

    if (p_igPushStyleVar_Vec2 && p_igPopStyleVar) {
        PadImVec2 lpad = {4.0f * sc, 1.5f * sc};
        p_igPushStyleVar_Vec2(IMGUI_STYLEVAR_FRAME_PAD, lpad);
        draw_layout_selector_row(sc, &cfg, &pad_det);
        p_igPopStyleVar(1);
    } else {
        draw_layout_selector_row(sc, &cfg, &pad_det);
    }
    pad_config_get(&cfg);
    eff_layout = pad_effective_layout(&cfg);

    if (InterlockedCompareExchange(&g_cap_active, 0, 0)) {
        if (g_cap_action != PAD_ACT_FUNC) {
            p_igTextColored(col_warn, "请按手柄按键绑定 [%s] 槽位 %d（支持单键或组合键，如按住 %s/%s 再按 %s/%s/%s/%s）... (Esc 取消)",
                            pad_action_label((PadAction)g_cap_action), g_cap_slot + 1,
                            pad_button_label(PAD_BTN_LB, eff_layout), pad_button_label(PAD_BTN_RB, eff_layout),
                            pad_button_label(PAD_BTN_X, eff_layout), pad_button_label(PAD_BTN_Y, eff_layout),
                            pad_button_label(PAD_BTN_A, eff_layout), pad_button_label(PAD_BTN_B, eff_layout));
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
        p_igTextColored(col_ok, "状态: 已就绪 (" RISEAIM_VERSION " 崛起重弩手感 · 局外与聊天不接管)");
    }

    PadImVec2 tbl_sz = {0.0f, 0.0f};
    int tbl_flags = IMGUI_TBL_BORDERS_INNER_H | IMGUI_TBL_ROW_BG;
    int pushed_vars = 0;
    if (p_igPushStyleVar_Vec2 && p_igPopStyleVar) {
        PadImVec2 cpad = {4.0f * sc, 1.1f * sc};
        PadImVec2 fpad = {4.0f * sc, 1.1f * sc};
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
            if (own.action_override[a]) {
                p_igTextColored(col_err, "%s [覆盖原生]", pad_action_label((PadAction)a));
            } else {
                p_igText("%s", pad_action_label((PadAction)a));
            }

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
    p_igTextColored(col_title, "手柄右摇杆灵敏度（仅手柄 · 0.50~2.00 · 步进 0.05 · 优先级：蹲射 > 瞄准 > 视角）");
    {
        int pushed_sens = 0;
        if (p_igPushStyleVar_Vec2 && p_igPopStyleVar) {
            PadImVec2 sfpad = {4.0f * sc, 1.5f * sc};
            p_igPushStyleVar_Vec2(IMGUI_STYLEVAR_FRAME_PAD, sfpad);
            pushed_sens = 1;
        }
        char aim_sens_lbl[64];
        PadButton aim_btn = (cfg.keys[PAD_ACT_AIM][0] != PAD_BTN_NONE) ? cfg.keys[PAD_ACT_AIM][0] : PAD_BTN_LT;
        snprintf(aim_sens_lbl, sizeof aim_sens_lbl, "瞄准灵敏度 (按住 %s)",
                 pad_button_label(aim_btn, eff_layout));
        draw_sens_row(sc, "视角灵敏度 (平时转视角)", "cam", PAD_SENS_CAM, cfg.cam_sens);
        draw_sens_row(sc, aim_sens_lbl,              "aim", PAD_SENS_AIM, cfg.aim_sens);
        draw_sens_row(sc, "蹲射灵敏度 (蹲射状态)",   "crh", PAD_SENS_CROUCH, cfg.crouch_sens);
        if (pushed_sens) p_igPopStyleVar(1);
    }
    {
        PadConfig latest;
        pad_config_get(&latest);
        const char *mname = (sens_live.mode == 2) ? "CROUCH" :
                            (sens_live.mode == 1) ? "AIM" : "CAM";
        float mval = (sens_live.mode == 2) ? latest.crouch_sens :
                     (sens_live.mode == 1) ? latest.aim_sens : latest.cam_sens;
        p_igTextColored(col_ok, "灵敏度 视角=%.2f 瞄准=%.2f 蹲射=%.2f · 当前=%s(%.2f)",
                        (double)latest.cam_sens, (double)latest.aim_sens,
                        (double)latest.crouch_sens, mname, (double)mval);
    }

    p_igSeparator();
    int test_cmd = g_pending_menu_test_cmd;
    g_pending_menu_test_cmd = 0;
    if (!test_cmd) test_cmd = consume_test_menu_cmd();

    PadImVec2 btn_reset = {176.0f * sc, 0.0f};
    if (p_igButton("恢复崛起默认 / Reset", btn_reset) || test_cmd == 1) {
        cancel_capture();
        char err[256] = "";
        pad_config_reset_defaults(err, sizeof err);
        g_has_saved_pos = 0;
        g_has_spawn_pos = 0;
        snprintf(g_ui_msg, sizeof g_ui_msg, "已恢复崛起默认键位 (rise_aim.ini 与内置默认一致)");
        g_ui_msg_err = 0;
    }
    p_igSameLine(0.0f, 8.0f * sc);
    PadImVec2 btn_del = {186.0f * sc, 0.0f};
    if (p_igButton("清除本地配置 / Clear INI", btn_del) || test_cmd == 2) {
        cancel_capture();
        char err[256] = "";
        if (pad_config_delete_local_ini(err, sizeof err)) {
            g_has_saved_pos = 0;
            snprintf(g_ui_msg, sizeof g_ui_msg, "已清除 rise_aim.ini，重启游戏将自动重新生成默认配置");
            g_ui_msg_err = 0;
        } else {
            snprintf(g_ui_msg, sizeof g_ui_msg, "清除配置失败: %s", err[0] ? err : "unknown");
            g_ui_msg_err = 1;
        }
    }
    p_igSameLine(0.0f, 8.0f * sc);
    PadImVec2 btn_diag = {172.0f * sc, 0.0f};
    if (p_igButton("导出诊断 / Export Diag", btn_diag) || test_cmd == 3) {
        char dpath[MAX_PATH] = "";
        if (pad_config_export_diagnostics(dpath, sizeof dpath)) {
            snprintf(g_ui_msg, sizeof g_ui_msg, "诊断已导出: %s", dpath);
            g_ui_msg_err = 0;
        } else {
            snprintf(g_ui_msg, sizeof g_ui_msg, "导出诊断失败 / Export failed");
            g_ui_msg_err = 1;
        }
    }
    p_igSameLine(0.0f, 8.0f * sc);
    PadImVec2 btn_reload = {144.0f * sc, 0.0f};
    if (p_igButton("重载 / Reload", btn_reload) || test_cmd == 4) {
        cancel_capture();
        if (pad_config_reload_now()) {
            snprintf(g_ui_msg, sizeof g_ui_msg, "已从 rise_aim.ini 重新加载");
            g_ui_msg_err = 0;
        } else {
            snprintf(g_ui_msg, sizeof g_ui_msg, "INI 存在冲突或错误，已保留安全配置");
            g_ui_msg_err = 1;
        }
    }
    if (pushed_outer && p_igPopStyleVar) {
        p_igPopStyleVar(1);
    }
}

static void maybe_save_window_pos(int force) {
    if (!g_has_cur_pos || pad_config_is_deleted()) return;
    /* Do not dirty rise_aim.ini with menu_pos_x/y unless user actually dragged the window */
    if (!g_has_saved_pos && g_has_spawn_pos &&
        g_cur_pos_x == g_spawn_pos_x && g_cur_pos_y == g_spawn_pos_y) {
        return;
    }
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
    float win_w = 820.0f * sc;
    float win_h = 840.0f * sc;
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
            if (!g_has_spawn_pos) {
                g_spawn_pos_x = g_cur_pos_x;
                g_spawn_pos_y = g_cur_pos_y;
                g_has_spawn_pos = 1;
            }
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
            open = p_igCollapsingHeader("Rise Aim - 崛起重弩手柄设置 (" RISEAIM_VERSION ")", IMGUI_TREENODE_DEFAULT_OPEN);
        } else {
            p_igText("Rise Aim " RISEAIM_VERSION " - 重弩手柄键位设置");
        }
        if (open) {
            PadImVec2 bsz = {200.0f * sc, 0.0f};
            if (p_igButton("打开独立悬浮窗 / Open Window", bsz)) {
                g_win_open = true;
                g_focus_req = 2;
                g_open_logged = 0;
                g_has_spawn_pos = 0;
            }
            p_igSpacing();
            draw_gamepad_contents(sc, "pad_binds_embedded");
        }
        return;
    }

    if (kind == FORGE_IMGUI_FREE_RENDER && p_igFindWindowByName) {
        pump_bg_test_cmd();
        unsigned char *fw = (unsigned char *)p_igFindWindowByName("forge");
        int forge_active = (fw && *(const uint8_t *)(fw + IMGUI_WINDOW_ACTIVE_OFFSET) != 0) ? 1 : 0;
        if (forge_active && !g_prev_forge_active) {
            g_win_open = true;
            g_focus_req = 2;
            g_open_logged = 0;
            g_has_spawn_pos = 0;
        }
        if (!forge_active && g_prev_forge_active) {
            maybe_save_window_pos(1);
            if (g_sens_dirty) {
                pad_config_flush_ini();
                g_sens_dirty = 0;
            }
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
        out[n++] = "riseaim - 崛起重弩手感 " RISEAIM_VERSION "  (手柄设置 → 左侧 Plugin UI)";
    }
    return n;
}

#if defined(_WIN64)
static int resolve_cimgui_symbols(HMODULE exe) {
    static const char *const k_names[38] = {
        "igBegin", "igEnd", "igSetNextWindowPos", "igSetNextWindowSize", "igSetNextWindowFocus",
        "igText", "igTextColored", "igSeparator", "igSameLine", "igSpacing",
        "igButton", "igSmallButton", "igPushID_Int", "igPopID",
        "igBeginTable", "igEndTable", "igTableSetupColumn", "igTableHeadersRow", "igTableNextRow",
        "igTableSetColumnIndex", "igAlignTextToFramePadding", "igIsKeyPressed_Bool",
        "igFindWindowByName", "igGetCurrentWindow", "igBringWindowToFocusFront",
        "igBringWindowToDisplayFront", "igCollapsingHeader_TreeNodeFlags", "igGetMainViewport",
        "igPushStyleVar_Vec2", "igPopStyleVar", "igSliderFloat", "igSetNextItemWidth",
        "igBeginCombo", "igEndCombo", "igSelectable_Bool",
        "igGetFont", "ImFont_IsGlyphInFont", "ImFont_AddRemapChar"
    };
    void *ptrs[38];
    const char *src = NULL;
    sym_resolve_cimgui_table(exe, k_names, 38, ptrs, &src, riseaim_log);

    p_igBegin                    = (fn_igBegin)ptrs[0];
    p_igEnd                      = (fn_igEnd)ptrs[1];
    p_igSetNextWindowPos         = (fn_igSetNextWindowPos)ptrs[2];
    p_igSetNextWindowSize        = (fn_igSetNextWindowSize)ptrs[3];
    p_igSetNextWindowFocus       = (fn_igSetNextWindowFocus)ptrs[4];
    p_igText                     = (fn_igText)ptrs[5];
    p_igTextColored              = (fn_igTextColored)ptrs[6];
    p_igSeparator                = (fn_igSeparator)ptrs[7];
    p_igSameLine                 = (fn_igSameLine)ptrs[8];
    p_igSpacing                  = (fn_igSpacing)ptrs[9];
    p_igButton                   = (fn_igButton)ptrs[10];
    p_igSmallButton              = (fn_igSmallButton)ptrs[11];
    p_igPushID_Int               = (fn_igPushID_Int)ptrs[12];
    p_igPopID                    = (fn_igPopID)ptrs[13];
    p_igBeginTable               = (fn_igBeginTable)ptrs[14];
    p_igEndTable                 = (fn_igEndTable)ptrs[15];
    p_igTableSetupColumn         = (fn_igTableSetupColumn)ptrs[16];
    p_igTableHeadersRow          = (fn_igTableHeadersRow)ptrs[17];
    p_igTableNextRow             = (fn_igTableNextRow)ptrs[18];
    p_igTableSetColumnIndex      = (fn_igTableSetColumnIndex)ptrs[19];
    p_igAlignTextToFramePadding  = (fn_igAlignTextToFramePadding)ptrs[20];
    p_igIsKeyPressed             = (fn_igIsKeyPressed_Bool)ptrs[21];
    p_igFindWindowByName         = (fn_igFindWindowByName)ptrs[22];
    p_igGetCurrentWindow         = (fn_igGetCurrentWindow)ptrs[23];
    p_igBringWindowToFocusFront  = (fn_igBringWindowToFocusFront)ptrs[24];
    p_igBringWindowToDisplayFront= (fn_igBringWindowToDisplayFront)ptrs[25];
    p_igCollapsingHeader         = (fn_igCollapsingHeader_TreeNodeFlags)ptrs[26];
    p_igGetMainViewport          = (fn_igGetMainViewport)ptrs[27];
    p_igPushStyleVar_Vec2        = (fn_igPushStyleVar_Vec2)ptrs[28];
    p_igPopStyleVar              = (fn_igPopStyleVar)ptrs[29];
    p_igSliderFloat              = (fn_igSliderFloat)ptrs[30];
    p_igSetNextItemWidth         = (fn_igSetNextItemWidth)ptrs[31];
    p_igBeginCombo               = (fn_igBeginCombo)ptrs[32];
    p_igEndCombo                 = (fn_igEndCombo)ptrs[33];
    p_igSelectable_Bool          = (fn_igSelectable_Bool)ptrs[34];
    p_igGetFont                  = (fn_igGetFont)ptrs[35];
    p_ImFont_IsGlyphInFont       = (fn_ImFont_IsGlyphInFont)ptrs[36];
    p_ImFont_AddRemapChar        = (fn_ImFont_AddRemapChar)ptrs[37];
    g_remapped_font              = NULL;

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
    if (!target) {
        riseaim_log("[riseaim/padmenu] skip forge_imgui_run: missing export\n");
        return 0;
    }
    if (!sym_install_x64_detour("forge_imgui_run", target, (const void *)hooked_forge_imgui_run,
                                14, &g_fir_detour, riseaim_log)) {
        return 0;
    }
    g_fir_tramp = (fn_forge_imgui_run)g_fir_detour.trampoline;
    return 1;
}

static int install_fpt_hook(HMODULE exe) {
    unsigned char *target = (unsigned char *)GetProcAddress(exe, "forge_plugin_titles");
    if (!target) {
        riseaim_log("[riseaim/padmenu] skip forge_plugin_titles: missing export\n");
        return 0;
    }
    if (!sym_install_x64_detour("forge_plugin_titles", target, (const void *)hooked_forge_plugin_titles,
                                14, &g_fpt_detour, riseaim_log)) {
        return 0;
    }
    g_fpt_tramp = (fn_forge_plugin_titles)g_fpt_detour.trampoline;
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
        riseaim_log("[riseaim/padmenu] skip: required cimgui symbols unresolved\n");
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
    test_vpad_detach();
#if defined(_WIN64)
    sym_remove_x64_detour(&g_fir_detour, riseaim_log);
    sym_remove_x64_detour(&g_fpt_detour, riseaim_log);
    Sleep(30);
#endif
}
