#include "version.h"
#include "pad_config.h"
#include "act_hook.h"
#include "sym_resolve.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

extern void riseaim_log(const char *fmt, ...);

#define GUEST_BASE_U64 0x10000000000ull
#define G2H_PTR(a) ((uintptr_t)(GUEST_BASE_U64 + (uint64_t)(a)))
#define G_LD8(a)   (*(const volatile uint8_t *)G2H_PTR(a))
#define G_LD32(a)  (*(const volatile uint32_t *)G2H_PTR(a))

#define OPT_MINUS_SWAP 0x43FBu
#define OPT_CTRL_TYPE  0x446Cu
#define OPT_PLUS_ACT   0x446Du
#define OPT_LR_ACT     0x446Eu
#define OPT_RSTICK_ACT 0x446Fu

#define GCTX_TCAM_CTRL 0x06Fu
#define GCTX_TCAM_ACT  0x070u
#define GCTX_TERRAIN   0x071u
#define GCTX_BLOOM     0x074u

/* SDL3 SDL_GamepadButton physical indices */
#define SDL_PAD_SOUTH 0
#define SDL_PAD_EAST 1
#define SDL_PAD_WEST 2
#define SDL_PAD_NORTH 3
#define SDL_PAD_LEFT_STICK 7
#define SDL_PAD_RIGHT_STICK 8
#define SDL_PAD_LEFT_SHOULDER 9
#define SDL_PAD_RIGHT_SHOULDER 10
#define SDL_PAD_DPAD_UP 11
#define SDL_PAD_DPAD_DOWN 12
#define SDL_PAD_DPAD_LEFT 13
#define SDL_PAD_DPAD_RIGHT 14

typedef struct PadBtnMeta {
    PadButton btn;
    const char *canonical;
    int act_code;
} PadBtnMeta;

static const PadBtnMeta k_buttons[PAD_BTN_COUNT] = {
    [PAD_BTN_NONE]       = {PAD_BTN_NONE,       "None",       0},
    [PAD_BTN_A]          = {PAD_BTN_A,          "A",          ACTHOOK_PAD_BASE + SDL_PAD_SOUTH},
    [PAD_BTN_B]          = {PAD_BTN_B,          "B",          ACTHOOK_PAD_BASE + SDL_PAD_EAST},
    [PAD_BTN_X]          = {PAD_BTN_X,          "X",          ACTHOOK_PAD_BASE + SDL_PAD_WEST},
    [PAD_BTN_Y]          = {PAD_BTN_Y,          "Y",          ACTHOOK_PAD_BASE + SDL_PAD_NORTH},
    [PAD_BTN_LB]         = {PAD_BTN_LB,         "LB",         ACTHOOK_PAD_BASE + SDL_PAD_LEFT_SHOULDER},
    [PAD_BTN_RB]         = {PAD_BTN_RB,         "RB",         ACTHOOK_PAD_BASE + SDL_PAD_RIGHT_SHOULDER},
    [PAD_BTN_LT]         = {PAD_BTN_LT,         "LT",         ACTHOOK_PAD_LT},
    [PAD_BTN_RT]         = {PAD_BTN_RT,         "RT",         ACTHOOK_PAD_RT},
    [PAD_BTN_L3]         = {PAD_BTN_L3,         "L3",         ACTHOOK_PAD_BASE + SDL_PAD_LEFT_STICK},
    [PAD_BTN_R3]         = {PAD_BTN_R3,         "R3",         ACTHOOK_PAD_BASE + SDL_PAD_RIGHT_STICK},
    [PAD_BTN_DPAD_UP]    = {PAD_BTN_DPAD_UP,    "DPAD_UP",    ACTHOOK_PAD_BASE + SDL_PAD_DPAD_UP},
    [PAD_BTN_DPAD_DOWN]  = {PAD_BTN_DPAD_DOWN,  "DPAD_DOWN",  ACTHOOK_PAD_BASE + SDL_PAD_DPAD_DOWN},
    [PAD_BTN_DPAD_LEFT]  = {PAD_BTN_DPAD_LEFT,  "DPAD_LEFT",  ACTHOOK_PAD_BASE + SDL_PAD_DPAD_LEFT},
    [PAD_BTN_DPAD_RIGHT] = {PAD_BTN_DPAD_RIGHT, "DPAD_RIGHT", ACTHOOK_PAD_BASE + SDL_PAD_DPAD_RIGHT},
    [PAD_BTN_FUNC]       = {PAD_BTN_FUNC,       "FUNC",       0},
};

typedef struct PadBtnAlias {
    const char *norm;
    PadButton btn;
} PadBtnAlias;

static const PadBtnAlias k_aliases[] = {
    {"none", PAD_BTN_NONE},
    {"unbound", PAD_BTN_NONE},
    {"a", PAD_BTN_A},
    {"south", PAD_BTN_A},
    {"padsouth", PAD_BTN_A},
    {"cross", PAD_BTN_A},
    {"b", PAD_BTN_B},
    {"east", PAD_BTN_B},
    {"padeast", PAD_BTN_B},
    {"circle", PAD_BTN_B},
    {"x", PAD_BTN_X},
    {"west", PAD_BTN_X},
    {"padwest", PAD_BTN_X},
    {"square", PAD_BTN_X},
    {"y", PAD_BTN_Y},
    {"north", PAD_BTN_Y},
    {"padnorth", PAD_BTN_Y},
    {"triangle", PAD_BTN_Y},
    {"lb", PAD_BTN_LB},
    {"l", PAD_BTN_LB},
    {"l1", PAD_BTN_LB},
    {"lshoulder", PAD_BTN_LB},
    {"leftshoulder", PAD_BTN_LB},
    {"padl1", PAD_BTN_LB},
    {"rb", PAD_BTN_RB},
    {"r", PAD_BTN_RB},
    {"r1", PAD_BTN_RB},
    {"rshoulder", PAD_BTN_RB},
    {"rightshoulder", PAD_BTN_RB},
    {"padr1", PAD_BTN_RB},
    {"lt", PAD_BTN_LT},
    {"zl", PAD_BTN_LT},
    {"l2", PAD_BTN_LT},
    {"ltrigger", PAD_BTN_LT},
    {"lefttrigger", PAD_BTN_LT},
    {"padl2", PAD_BTN_LT},
    {"rt", PAD_BTN_RT},
    {"zr", PAD_BTN_RT},
    {"r2", PAD_BTN_RT},
    {"rtrigger", PAD_BTN_RT},
    {"righttrigger", PAD_BTN_RT},
    {"padr2", PAD_BTN_RT},
    {"l3", PAD_BTN_L3},
    {"ls", PAD_BTN_L3},
    {"lstick", PAD_BTN_L3},
    {"leftstick", PAD_BTN_L3},
    {"padl3", PAD_BTN_L3},
    {"r3", PAD_BTN_R3},
    {"rs", PAD_BTN_R3},
    {"rstick", PAD_BTN_R3},
    {"rightstick", PAD_BTN_R3},
    {"padr3", PAD_BTN_R3},
    {"dpadup", PAD_BTN_DPAD_UP},
    {"dpup", PAD_BTN_DPAD_UP},
    {"up", PAD_BTN_DPAD_UP},
    {"dpaddown", PAD_BTN_DPAD_DOWN},
    {"dpdown", PAD_BTN_DPAD_DOWN},
    {"down", PAD_BTN_DPAD_DOWN},
    {"dpadleft", PAD_BTN_DPAD_LEFT},
    {"dpleft", PAD_BTN_DPAD_LEFT},
    {"left", PAD_BTN_DPAD_LEFT},
    {"dpadright", PAD_BTN_DPAD_RIGHT},
    {"dpright", PAD_BTN_DPAD_RIGHT},
    {"right", PAD_BTN_DPAD_RIGHT},
    {"func", PAD_BTN_FUNC},
    {"function", PAD_BTN_FUNC},
};

typedef struct PadActMeta {
    const char *ini_key;
    const char *label;
    PadButton def1;
    PadButton def_mod1;
    PadButton def2;
} PadActMeta;

static const PadActMeta k_actions[PAD_ACT_COUNT] = {
    [PAD_ACT_AIM]        = {"pad_aim",        "瞄准",      PAD_BTN_LT,   PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_SHOOT]      = {"pad_shoot",      "射击",      PAD_BTN_RT,   PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_SHEATHE]    = {"pad_sheathe",    "收刀",      PAD_BTN_X,    PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_RELOAD]     = {"pad_reload",     "装填",      PAD_BTN_Y,    PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_DODGE]      = {"pad_dodge",      "翻滚",      PAD_BTN_A,    PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_INTERACT]   = {"pad_interact",   "交互/确定", PAD_BTN_B,    PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_CROUCH]     = {"pad_crouch",     "蹲射",      PAD_BTN_B,    PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_SNEAK]      = {"pad_sneak",      "蹲下",      PAD_BTN_L3,   PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_LOCK]       = {"pad_lock",       "锁定",      PAD_BTN_R3,   PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_FUNC]       = {"pad_func",       "功能键",    PAD_BTN_LB,   PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_RUN]        = {"pad_run",        "奔跑",      PAD_BTN_RB,   PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_AMMO_UP]    = {"pad_ammo_up",    "切弹药上",  PAD_BTN_Y,    PAD_BTN_FUNC, PAD_BTN_NONE},
    [PAD_ACT_AMMO_DOWN]  = {"pad_ammo_down",  "切弹药下",  PAD_BTN_A,    PAD_BTN_FUNC, PAD_BTN_NONE},
    [PAD_ACT_ITEM_LEFT]  = {"pad_item_left",  "切道具左",  PAD_BTN_X,    PAD_BTN_FUNC, PAD_BTN_NONE},
    [PAD_ACT_ITEM_RIGHT] = {"pad_item_right", "切道具右",  PAD_BTN_B,    PAD_BTN_FUNC, PAD_BTN_NONE},
    [PAD_ACT_ART1]       = {"pad_art1",       "狩技1",     PAD_BTN_X,    PAD_BTN_RB,   PAD_BTN_NONE},
    [PAD_ACT_ART2]       = {"pad_art2",       "狩技2",     PAD_BTN_Y,    PAD_BTN_RB,   PAD_BTN_NONE},
    [PAD_ACT_ART3]       = {"pad_art3",       "狩技3",     PAD_BTN_B,    PAD_BTN_RB,   PAD_BTN_NONE},
    [PAD_ACT_CHAT]       = {"pad_chat",       "聊天(可选)",PAD_BTN_NONE, PAD_BTN_NONE, PAD_BTN_NONE},
};

static const char k_default_riseaim_header[] =
    "[RiseAim]\n"
    "Enabled=1\n"
    "ProbeOnly=0\n"
    "ProbeIntervalMs=250\n"
    "CameraDiagnostics=0\n"
    "MaxTurnRateDeg=0\n"
    "Sensitivity=1.0\n"
    "AimFOV=1.12\n"
    "\n"
    "aim_strafe=1\n"
    "aim_snap_cap=180\n"
    "trace_on_jump=0\n"
    "trace_always=0\n"
    "; trace_dir=%LOCALAPPDATA%\\MHGU\n"
    "\n";

static SRWLOCK g_pad_lock = SRWLOCK_INIT;
static PadConfig g_cfg;
static RiseGameOpts g_gameopts;
static int g_gameopts_logged;
static RiseGateDiag g_gate_diag;
static RiseArtStatus g_art_status;
static volatile LONG g_cfg_gen = 1;
static volatile LONG g_gameopts_gen = 1;
static volatile LONG g_sens_bits[3];
static volatile LONG g_sens_live_mode;
static volatile LONG g_sens_live_bits;
static RisePadDetectInfo g_pad_det = {0, 0, 0, 0, 0, 0, PAD_LAYOUT_XBOX, "none", "none", ""};
static volatile LONG g_detected_layout = PAD_LAYOUT_XBOX;
static volatile LONG g_cfg_layout_mode = PAD_LAYOUT_AUTO;
static int g_pad_det_logged;
static int g_pad_sdl_missing_logged;
static int g_pad_det_has_prev_type;
static PadLayout g_pad_det_prev_type = PAD_LAYOUT_XBOX;
static char g_ini_path[MAX_PATH];
static WIN32_FILE_ATTRIBUTE_DATA g_last_attr;
static int g_last_attr_valid;
static volatile LONG g_ini_deleted;

/* Dynamic SDL3 controller detection pointers (never use XInputGetCapabilities) */
typedef uint32_t *(*fn_SDL_GetGamepads)(int *count);
typedef void (*fn_SDL_free)(void *mem);
typedef void *(*fn_SDL_GetGamepadFromID)(uint32_t instance_id);
typedef int (*fn_SDL_GetGamepadType)(void *gamepad);
typedef int (*fn_SDL_GetGamepadTypeForID)(uint32_t instance_id);
typedef const char *(*fn_SDL_GetGamepadName)(void *gamepad);
typedef const char *(*fn_SDL_GetGamepadNameForID)(uint32_t instance_id);
typedef const char *(*fn_SDL_GetJoystickNameForID)(uint32_t instance_id);
typedef uint16_t (*fn_SDL_GetGamepadVendor)(void *gamepad);
typedef uint16_t (*fn_SDL_GetGamepadVendorForID)(uint32_t instance_id);
typedef uint16_t (*fn_SDL_GetJoystickVendorForID)(uint32_t instance_id);
typedef uint16_t (*fn_SDL_GetGamepadProduct)(void *gamepad);
typedef uint16_t (*fn_SDL_GetGamepadProductForID)(uint32_t instance_id);
typedef uint16_t (*fn_SDL_GetJoystickProductForID)(uint32_t instance_id);
typedef int (*fn_SDL_GetGamepadButton)(void *gamepad, int button);

static fn_SDL_GetGamepads p_SDL_GetGamepads;
static fn_SDL_free p_SDL_free;
static fn_SDL_GetGamepadFromID p_SDL_GetGamepadFromID;
static fn_SDL_GetGamepadType p_SDL_GetGamepadType;
static fn_SDL_GetGamepadTypeForID p_SDL_GetGamepadTypeForID;
static fn_SDL_GetGamepadName p_SDL_GetGamepadName;
static fn_SDL_GetGamepadNameForID p_SDL_GetGamepadNameForID;
static fn_SDL_GetJoystickNameForID p_SDL_GetJoystickNameForID;
static fn_SDL_GetGamepadVendor p_SDL_GetGamepadVendor;
static fn_SDL_GetGamepadVendorForID p_SDL_GetGamepadVendorForID;
static fn_SDL_GetJoystickVendorForID p_SDL_GetJoystickVendorForID;
static fn_SDL_GetGamepadProduct p_SDL_GetGamepadProduct;
static fn_SDL_GetGamepadProductForID p_SDL_GetGamepadProductForID;
static fn_SDL_GetJoystickProductForID p_SDL_GetJoystickProductForID;
static fn_SDL_GetGamepadButton p_SDL_GetGamepadButton;
static int g_sdl_api_ready;

static int resolve_sdl3_gamepad_api(void) {
    if (g_sdl_api_ready) return 1;
    HMODULE sdl = GetModuleHandleA("SDL3.dll");
    if (!sdl) return 0;
    p_SDL_GetGamepads = (fn_SDL_GetGamepads)GetProcAddress(sdl, "SDL_GetGamepads");
    p_SDL_free = (fn_SDL_free)GetProcAddress(sdl, "SDL_free");
    if (!p_SDL_GetGamepads || !p_SDL_free) {
        p_SDL_GetGamepads = NULL;
        p_SDL_free = NULL;
        return 0;
    }
    p_SDL_GetGamepadFromID = (fn_SDL_GetGamepadFromID)GetProcAddress(sdl, "SDL_GetGamepadFromID");
    p_SDL_GetGamepadType = (fn_SDL_GetGamepadType)GetProcAddress(sdl, "SDL_GetGamepadType");
    p_SDL_GetGamepadTypeForID = (fn_SDL_GetGamepadTypeForID)GetProcAddress(sdl, "SDL_GetGamepadTypeForID");
    p_SDL_GetGamepadName = (fn_SDL_GetGamepadName)GetProcAddress(sdl, "SDL_GetGamepadName");
    p_SDL_GetGamepadNameForID = (fn_SDL_GetGamepadNameForID)GetProcAddress(sdl, "SDL_GetGamepadNameForID");
    p_SDL_GetJoystickNameForID = (fn_SDL_GetJoystickNameForID)GetProcAddress(sdl, "SDL_GetJoystickNameForID");
    p_SDL_GetGamepadVendor = (fn_SDL_GetGamepadVendor)GetProcAddress(sdl, "SDL_GetGamepadVendor");
    p_SDL_GetGamepadVendorForID = (fn_SDL_GetGamepadVendorForID)GetProcAddress(sdl, "SDL_GetGamepadVendorForID");
    p_SDL_GetJoystickVendorForID = (fn_SDL_GetJoystickVendorForID)GetProcAddress(sdl, "SDL_GetJoystickVendorForID");
    p_SDL_GetGamepadProduct = (fn_SDL_GetGamepadProduct)GetProcAddress(sdl, "SDL_GetGamepadProduct");
    p_SDL_GetGamepadProductForID = (fn_SDL_GetGamepadProductForID)GetProcAddress(sdl, "SDL_GetGamepadProductForID");
    p_SDL_GetJoystickProductForID = (fn_SDL_GetJoystickProductForID)GetProcAddress(sdl, "SDL_GetJoystickProductForID");
    p_SDL_GetGamepadButton = (fn_SDL_GetGamepadButton)GetProcAddress(sdl, "SDL_GetGamepadButton");
    g_sdl_api_ready = 1;
    return 1;
}

float pad_sens_clamp(float v) {
    if (!isfinite(v)) return PAD_DEFAULT_CAM_SENS;
    if (v < PAD_SENS_MIN) v = PAD_SENS_MIN;
    if (v > PAD_SENS_MAX) v = PAD_SENS_MAX;
    float stepped = floorf(v * 20.0f + 0.5f) / 20.0f;
    if (stepped < PAD_SENS_MIN) stepped = PAD_SENS_MIN;
    if (stepped > PAD_SENS_MAX) stepped = PAD_SENS_MAX;
    return stepped;
}

void pad_diag_update_gate(const RiseGateDiag *diag) {
    if (!diag) return;
    AcquireSRWLockExclusive(&g_pad_lock);
    g_gate_diag = *diag;
    ReleaseSRWLockExclusive(&g_pad_lock);
}

void pad_diag_get_gate(RiseGateDiag *out) {
    if (!out) return;
    AcquireSRWLockShared(&g_pad_lock);
    *out = g_gate_diag;
    ReleaseSRWLockShared(&g_pad_lock);
}

void pad_diag_update_art(const RiseArtStatus *st) {
    if (!st) return;
    AcquireSRWLockExclusive(&g_pad_lock);
    g_art_status = *st;
    ReleaseSRWLockExclusive(&g_pad_lock);
}

void pad_diag_get_art(RiseArtStatus *out) {
    if (!out) return;
    AcquireSRWLockShared(&g_pad_lock);
    *out = g_art_status;
    ReleaseSRWLockShared(&g_pad_lock);
}

static LONG float_to_bits(float v) {
    LONG b = 0;
    memcpy(&b, &v, sizeof b);
    return b;
}

static float bits_to_float(LONG b, float def_val) {
    if (!b) return def_val;
    float v = def_val;
    memcpy(&v, &b, sizeof v);
    return (v >= PAD_SENS_MIN && v <= PAD_SENS_MAX) ? v : def_val;
}

static void sync_cfg_atomics_locked(void) {
    InterlockedExchange(&g_cfg_layout_mode, (LONG)g_cfg.layout_mode);
    InterlockedExchange(&g_sens_bits[0], float_to_bits(g_cfg.cam_sens));
    InterlockedExchange(&g_sens_bits[1], float_to_bits(g_cfg.aim_sens));
    InterlockedExchange(&g_sens_bits[2], float_to_bits(g_cfg.crouch_sens));
    InterlockedIncrement(&g_cfg_gen);
}

long pad_config_generation(void) {
    return (long)InterlockedCompareExchange(&g_cfg_gen, 0, 0);
}

long pad_gameopts_generation(void) {
    return (long)InterlockedCompareExchange(&g_gameopts_gen, 0, 0);
}

float pad_config_sens(int mode) {
    /* Lock-free hot path: read atomic IEEE-754 sensitivity bits populated
       on init/reload/edit and update live diagnostic snapshot only on change. */
    int idx = (mode == 2) ? 2 : (mode == 1) ? 1 : 0;
    LONG bits = InterlockedCompareExchange(&g_sens_bits[idx], 0, 0);
    float val = bits_to_float(bits, 1.0f);
    LONG cur_bits = float_to_bits(val);
    if (InterlockedCompareExchange(&g_sens_live_mode, 0, 0) != (LONG)idx ||
        InterlockedCompareExchange(&g_sens_live_bits, 0, 0) != cur_bits) {
        InterlockedExchange(&g_sens_live_mode, (LONG)idx);
        InterlockedExchange(&g_sens_live_bits, cur_bits);
    }
    return val;
}

void pad_diag_get_sens_live(RiseSensLive *out) {
    if (!out) return;
    out->mode = (int)InterlockedCompareExchange(&g_sens_live_mode, 0, 0);
    out->value = bits_to_float(InterlockedCompareExchange(&g_sens_live_bits, 0, 0), PAD_DEFAULT_CAM_SENS);
}

static void norm_tok(const char *src, char *dst, size_t sz) {
    size_t n = 0;
    for (; src && *src && n + 1 < sz; src++) {
        unsigned char c = (unsigned char)*src;
        if (!isspace(c) && c != '_' && c != '-') {
            dst[n++] = (char)tolower(c);
        }
    }
    dst[n] = '\0';
}

static char *trim_s(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static int is_dpad_btn(PadButton b) {
    return b == PAD_BTN_DPAD_UP || b == PAD_BTN_DPAD_DOWN ||
           b == PAD_BTN_DPAD_LEFT || b == PAD_BTN_DPAD_RIGHT;
}

static int is_face_btn(PadButton b) {
    return b == PAD_BTN_A || b == PAD_BTN_B || b == PAD_BTN_X || b == PAD_BTN_Y;
}

static int guest_readable_pc(uint32_t addr, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t p = G2H_PTR(addr);
    if (!VirtualQuery((const void *)p, &mbi, sizeof mbi)) return 0;
    if (mbi.State != MEM_COMMIT) return 0;
    if (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) return 0;
    return p + n <= (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
}

static int sane_guest_pc(uint32_t a) {
    return a >= 0x08000000u && a < 0xF0000000u && (a & 3u) == 0u;
}

int pad_button_to_act_code(PadButton b) {
    if (b <= PAD_BTN_NONE || b >= PAD_BTN_PHYS_COUNT) return 0;
    return k_buttons[b].act_code;
}

PadButton pad_button_from_act_code(int code) {
    for (int i = 1; i < PAD_BTN_PHYS_COUNT; i++) {
        if (k_buttons[i].act_code == code) return (PadButton)i;
    }
    return PAD_BTN_NONE;
}

const char *pad_layout_ini_name(PadLayout mode) {
    switch (mode) {
    case PAD_LAYOUT_XBOX:   return "xbox";
    case PAD_LAYOUT_SWITCH: return "switch";
    case PAD_LAYOUT_PS4:    return "ps4";
    default:                return "auto";
    }
}

const char *pad_layout_ui_title(PadLayout eff) {
    switch (eff) {
    case PAD_LAYOUT_SWITCH: return "Switch Pro";
    case PAD_LAYOUT_PS4:    return "PS4";
    case PAD_LAYOUT_XBOX:   return "Xbox";
    default:                return "自动";
    }
}

int pad_layout_parse(const char *tok, PadLayout *out) {
    char norm[64];
    norm_tok(tok, norm, sizeof norm);
    if (!norm[0]) return 0;
    PadLayout v = PAD_LAYOUT_AUTO;
    if (strcmp(norm, "auto") == 0 || strcmp(norm, "default") == 0) {
        v = PAD_LAYOUT_AUTO;
    } else if (strcmp(norm, "xbox") == 0 || strcmp(norm, "xbox360") == 0 ||
               strcmp(norm, "xboxone") == 0 || strcmp(norm, "xinput") == 0) {
        v = PAD_LAYOUT_XBOX;
    } else if (strcmp(norm, "switch") == 0 || strcmp(norm, "switchpro") == 0 ||
               strcmp(norm, "ns") == 0 || strcmp(norm, "nintendo") == 0 ||
               strcmp(norm, "joycon") == 0) {
        v = PAD_LAYOUT_SWITCH;
    } else if (strcmp(norm, "ps4") == 0 || strcmp(norm, "ps") == 0 ||
               strcmp(norm, "ps3") == 0 || strcmp(norm, "ps5") == 0 ||
               strcmp(norm, "playstation") == 0 || strcmp(norm, "dualshock") == 0 ||
               strcmp(norm, "dualsense") == 0) {
        v = PAD_LAYOUT_PS4;
    } else {
        return 0;
    }
    if (out) *out = v;
    return 1;
}

/* SDL3 SDL_GamepadType enum values verified from SDL 3.4.18 SDL_GetGamepadStringForType:
 * 2=xbox360, 3=xboxone, 4=ps3, 5=ps4, 6=ps5,
 * 7=switchpro, 8=joyconleft, 9=joyconright, 10=joyconpair */
PadLayout pad_classify_controller(int sdl_type, uint16_t vid, uint16_t pid,
                                  const char **out_type_tag, const char **out_src) {
    (void)pid;
    if (sdl_type == 2 || sdl_type == 3) {
        if (out_type_tag) *out_type_tag = "xbox";
        if (out_src) *out_src = "sdl";
        return PAD_LAYOUT_XBOX;
    }
    if (sdl_type == 4 || sdl_type == 5 || sdl_type == 6) {
        if (out_type_tag) *out_type_tag = "ps4";
        if (out_src) *out_src = "sdl";
        return PAD_LAYOUT_PS4;
    }
    if (sdl_type >= 7 && sdl_type <= 10) {
        if (out_type_tag) *out_type_tag = "switch";
        if (out_src) *out_src = "sdl";
        return PAD_LAYOUT_SWITCH;
    }
    /* Fallback to USB Vendor ID table */
    if (vid == 0x045Eu) {
        if (out_type_tag) *out_type_tag = "xbox";
        if (out_src) *out_src = "vid";
        return PAD_LAYOUT_XBOX;
    }
    if (vid == 0x054Cu) {
        if (out_type_tag) *out_type_tag = "ps4";
        if (out_src) *out_src = "vid";
        return PAD_LAYOUT_PS4;
    }
    if (vid == 0x057Eu) {
        if (out_type_tag) *out_type_tag = "switch";
        if (out_src) *out_src = "vid";
        return PAD_LAYOUT_SWITCH;
    }
    /* Unknown controller: positional Xbox fallback */
    if (out_type_tag) *out_type_tag = "unknown";
    if (out_src) *out_src = "fallback";
    return PAD_LAYOUT_XBOX;
}

PadLayout pad_effective_layout(const PadConfig *cfg) {
    PadLayout mode = cfg ? cfg->layout_mode
                         : (PadLayout)InterlockedCompareExchange(&g_cfg_layout_mode, 0, 0);
    if (mode == PAD_LAYOUT_XBOX || mode == PAD_LAYOUT_SWITCH || mode == PAD_LAYOUT_PS4) {
        return mode;
    }
    PadLayout det = (PadLayout)InterlockedCompareExchange(&g_detected_layout, 0, 0);
    if (det != PAD_LAYOUT_XBOX && det != PAD_LAYOUT_SWITCH && det != PAD_LAYOUT_PS4) {
        return PAD_LAYOUT_XBOX;
    }
    return det;
}

const char *pad_button_label(PadButton b, PadLayout eff) {
    if (b < PAD_BTN_NONE || b >= PAD_BTN_COUNT) return "None";
    if (eff == PAD_LAYOUT_SWITCH) {
        switch (b) {
        case PAD_BTN_A:  return "B";
        case PAD_BTN_B:  return "A";
        case PAD_BTN_X:  return "Y";
        case PAD_BTN_Y:  return "X";
        case PAD_BTN_LB: return "L";
        case PAD_BTN_RB: return "R";
        case PAD_BTN_LT: return "ZL";
        case PAD_BTN_RT: return "ZR";
        default: break;
        }
    } else if (eff == PAD_LAYOUT_PS4) {
        switch (b) {
        case PAD_BTN_A:  return "\xe2\x9c\x95"; /* ✕ U+2715 */
        case PAD_BTN_B:  return "\xe2\x97\x8b"; /* ○ U+25CB */
        case PAD_BTN_X:  return "\xe2\x96\xa1"; /* □ U+25A1 */
        case PAD_BTN_Y:  return "\xe2\x96\xb3"; /* △ U+25B3 */
        case PAD_BTN_LB: return "L1";
        case PAD_BTN_RB: return "R1";
        case PAD_BTN_LT: return "L2";
        case PAD_BTN_RT: return "R2";
        default: break;
        }
    }
    return k_buttons[b].canonical;
}

const char *pad_layout_menu_pair_label(PadLayout eff) {
    switch (eff) {
    case PAD_LAYOUT_SWITCH: return "\xe2\x88\x92/+"; /* −/+ */
    case PAD_LAYOUT_PS4:    return "Share/Options";
    default:                return "View/Menu";
    }
}

const char *pad_layout_menu_back_label(PadLayout eff) {
    switch (eff) {
    case PAD_LAYOUT_SWITCH: return "\xe2\x88\x92"; /* − */
    case PAD_LAYOUT_PS4:    return "Share";
    default:                return "View";
    }
}

static int ci_contains(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) return 1;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] && tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

static int pad_matches_env_filter(uint16_t vid, uint16_t pid, const char *name) {
    char sel[128] = "";
    DWORD n = GetEnvironmentVariableA("MHGU_PAD", sel, sizeof sel);
    if (!n || n >= sizeof sel || !sel[0]) return 1;
    unsigned fvid = 0, fpid = 0;
    if (sscanf(sel, "%4x:%4x", &fvid, &fpid) == 2) {
        return vid == (uint16_t)fvid && pid == (uint16_t)fpid;
    }
    return ci_contains(name ? name : "", sel);
}

static void query_sdl_pad_attrs(uint32_t jid, int *out_type, uint16_t *out_vid,
                                uint16_t *out_pid, char *out_name, size_t name_sz) {
    void *gp = p_SDL_GetGamepadFromID ? p_SDL_GetGamepadFromID(jid) : NULL;
    int st = 0;
    if (gp && p_SDL_GetGamepadType) st = p_SDL_GetGamepadType(gp);
    if (st == 0 && p_SDL_GetGamepadTypeForID) st = p_SDL_GetGamepadTypeForID(jid);

    uint16_t vid = 0;
    if (gp && p_SDL_GetGamepadVendor) vid = p_SDL_GetGamepadVendor(gp);
    if (!vid && p_SDL_GetGamepadVendorForID) vid = p_SDL_GetGamepadVendorForID(jid);
    if (!vid && p_SDL_GetJoystickVendorForID) vid = p_SDL_GetJoystickVendorForID(jid);

    uint16_t pid = 0;
    if (gp && p_SDL_GetGamepadProduct) pid = p_SDL_GetGamepadProduct(gp);
    if (!pid && p_SDL_GetGamepadProductForID) pid = p_SDL_GetGamepadProductForID(jid);
    if (!pid && p_SDL_GetJoystickProductForID) pid = p_SDL_GetJoystickProductForID(jid);

    const char *nm = NULL;
    if (gp && p_SDL_GetGamepadName) nm = p_SDL_GetGamepadName(gp);
    if ((!nm || !nm[0]) && p_SDL_GetGamepadNameForID) nm = p_SDL_GetGamepadNameForID(jid);
    if ((!nm || !nm[0]) && p_SDL_GetJoystickNameForID) nm = p_SDL_GetJoystickNameForID(jid);

    if (out_type) *out_type = st;
    if (out_vid) *out_vid = vid;
    if (out_pid) *out_pid = pid;
    if (out_name && name_sz) {
        snprintf(out_name, name_sz, "%s", (nm && nm[0]) ? nm : "Unknown Gamepad");
    }
}

int pad_layout_poll_sdl(int force_log) {
    if (!resolve_sdl3_gamepad_api()) {
        if (!force_log) {
            AcquireSRWLockShared(&g_pad_lock);
            int already = g_pad_sdl_missing_logged;
            ReleaseSRWLockShared(&g_pad_lock);
            if (already) return 0;
        }
        int do_log = 0;
        AcquireSRWLockExclusive(&g_pad_lock);
        g_pad_det.sdl_ok = 0;
        g_pad_det.connected = 0;
        g_pad_det.jid = 0;
        g_pad_det.vid = 0;
        g_pad_det.pid = 0;
        g_pad_det.detected = PAD_LAYOUT_XBOX;
        InterlockedExchange(&g_detected_layout, (LONG)PAD_LAYOUT_XBOX);
        snprintf(g_pad_det.type_tag, sizeof g_pad_det.type_tag, "unknown");
        snprintf(g_pad_det.src, sizeof g_pad_det.src, "fallback");
        g_pad_det.name[0] = '\0';
        if (!g_pad_sdl_missing_logged || force_log) {
            g_pad_sdl_missing_logged = 1;
            do_log = 1;
        }
        ReleaseSRWLockExclusive(&g_pad_lock);
        if (do_log) {
            riseaim_log("[riseaim/pad] type=unknown fallback=xbox\n");
        }
        return 0;
    }

    int count = 0;
    uint32_t *ids = p_SDL_GetGamepads(&count);

    AcquireSRWLockShared(&g_pad_lock);
    uint32_t prev_jid = g_pad_det.jid;
    PadLayout cfg_mode = g_cfg.layout_mode;
    ReleaseSRWLockShared(&g_pad_lock);

    uint32_t chosen_jid = 0;
    int chosen_type = 0;
    uint16_t chosen_vid = 0, chosen_pid = 0;
    char chosen_name[96] = "";

    if (ids && count > 0) {
        uint32_t first_match = 0;
        uint32_t pressed_match = 0;
        int prev_still_present = 0;

        for (int i = 0; i < count; i++) {
            uint32_t jid = ids[i];
            int st = 0;
            uint16_t vid = 0, pid = 0;
            char nm[96] = "";
            query_sdl_pad_attrs(jid, &st, &vid, &pid, nm, sizeof nm);
            if (!pad_matches_env_filter(vid, pid, nm)) continue;
            if (!first_match) first_match = jid;
            if (jid == prev_jid) prev_still_present = 1;
            if (!pressed_match && p_SDL_GetGamepadFromID && p_SDL_GetGamepadButton) {
                void *gp = p_SDL_GetGamepadFromID(jid);
                if (gp) {
                    for (int b = 0; b <= 14; b++) {
                        if (p_SDL_GetGamepadButton(gp, b)) {
                            pressed_match = jid;
                            break;
                        }
                    }
                }
            }
        }

        if (pressed_match) chosen_jid = pressed_match;
        else if (prev_still_present) chosen_jid = prev_jid;
        else chosen_jid = first_match;

        if (chosen_jid) {
            query_sdl_pad_attrs(chosen_jid, &chosen_type, &chosen_vid, &chosen_pid,
                                chosen_name, sizeof chosen_name);
        }
    }
    if (ids) p_SDL_free(ids);

    RisePadDetectInfo cur;
    memset(&cur, 0, sizeof cur);
    cur.sdl_ok = 1;
    if (chosen_jid) {
        const char *ttag = "unknown";
        const char *tsrc = "fallback";
        cur.connected = 1;
        cur.jid = chosen_jid;
        cur.sdl_type = chosen_type;
        cur.vid = chosen_vid;
        cur.pid = chosen_pid;
        cur.detected = pad_classify_controller(chosen_type, chosen_vid, chosen_pid, &ttag, &tsrc);
        snprintf(cur.type_tag, sizeof cur.type_tag, "%s", ttag);
        snprintf(cur.src, sizeof cur.src, "%s", tsrc);
        snprintf(cur.name, sizeof cur.name, "%s", chosen_name);
    } else {
        cur.connected = 0;
        cur.detected = PAD_LAYOUT_XBOX;
        snprintf(cur.type_tag, sizeof cur.type_tag, "none");
        snprintf(cur.src, sizeof cur.src, "sdl");
        cur.name[0] = '\0';
    }

    int changed = 0;
    int type_switched = 0;
    PadLayout old_type = PAD_LAYOUT_XBOX;

    if (!force_log) {
        AcquireSRWLockShared(&g_pad_lock);
        int same = g_pad_det_logged &&
                   g_pad_det.connected == cur.connected &&
                   g_pad_det.jid == cur.jid &&
                   g_pad_det.detected == cur.detected &&
                   g_pad_det.vid == cur.vid &&
                   g_pad_det.pid == cur.pid &&
                   strcmp(g_pad_det.type_tag, cur.type_tag) == 0 &&
                   (!cur.connected || (g_pad_det_has_prev_type && g_pad_det_prev_type == cur.detected));
        ReleaseSRWLockShared(&g_pad_lock);
        if (same) return cur.connected;
    }

    AcquireSRWLockExclusive(&g_pad_lock);
    cfg_mode = g_cfg.layout_mode;
    if (!g_pad_det_logged ||
        g_pad_det.connected != cur.connected ||
        g_pad_det.jid != cur.jid ||
        g_pad_det.detected != cur.detected ||
        g_pad_det.vid != cur.vid ||
        g_pad_det.pid != cur.pid ||
        strcmp(g_pad_det.type_tag, cur.type_tag) != 0) {
        changed = 1;
    }
    if (cur.connected) {
        if (g_pad_det_has_prev_type && g_pad_det_prev_type != cur.detected) {
            type_switched = 1;
            old_type = g_pad_det_prev_type;
        }
        g_pad_det_has_prev_type = 1;
        g_pad_det_prev_type = cur.detected;
    }
    g_pad_det = cur;
    InterlockedExchange(&g_detected_layout, (LONG)cur.detected);
    g_pad_det_logged = 1;
    ReleaseSRWLockExclusive(&g_pad_lock);

    if (changed || force_log) {
        PadLayout eff = (cfg_mode != PAD_LAYOUT_AUTO) ? cfg_mode : cur.detected;
        const char *eff_s = pad_layout_ini_name(eff);
        if (!cur.connected) {
            riseaim_log("[riseaim/pad] type=none src=sdl fallback=xbox layout=%s\n", eff_s);
        } else if (strcmp(cur.type_tag, "unknown") == 0) {
            riseaim_log("[riseaim/pad] type=unknown fallback=xbox name=\"%s\" vid=%04X pid=%04X layout=%s\n",
                        cur.name, (unsigned)cur.vid, (unsigned)cur.pid, eff_s);
        } else {
            riseaim_log("[riseaim/pad] type=%s src=%s name=\"%s\" vid=%04X pid=%04X layout=%s\n",
                        cur.type_tag, cur.src, cur.name,
                        (unsigned)cur.vid, (unsigned)cur.pid, eff_s);
        }
        if (type_switched) {
            if (cfg_mode == PAD_LAYOUT_AUTO) {
                riseaim_log("[riseaim/pad] type %s -> %s, layout updated\n",
                            pad_layout_ini_name(old_type), pad_layout_ini_name(cur.detected));
            } else {
                riseaim_log("[riseaim/pad] type %s -> %s, manual layout=%s kept\n",
                            pad_layout_ini_name(old_type), pad_layout_ini_name(cur.detected), eff_s);
            }
        }
    }
    return cur.connected;
}

void pad_layout_get_detect(RisePadDetectInfo *out) {
    if (!out) return;
    AcquireSRWLockShared(&g_pad_lock);
    *out = g_pad_det;
    ReleaseSRWLockShared(&g_pad_lock);
}

void pad_layout_set_detect_for_test(const RisePadDetectInfo *det) {
    AcquireSRWLockExclusive(&g_pad_lock);
    if (det) {
        g_pad_det = *det;
        InterlockedExchange(&g_detected_layout, (LONG)det->detected);
        g_pad_det_logged = 1;
        if (det->connected) {
            g_pad_det_has_prev_type = 1;
            g_pad_det_prev_type = det->detected;
        }
    } else {
        memset(&g_pad_det, 0, sizeof g_pad_det);
        g_pad_det.detected = PAD_LAYOUT_XBOX;
        InterlockedExchange(&g_detected_layout, (LONG)PAD_LAYOUT_XBOX);
        snprintf(g_pad_det.type_tag, sizeof g_pad_det.type_tag, "none");
        snprintf(g_pad_det.src, sizeof g_pad_det.src, "none");
        g_pad_det_logged = 0;
        g_pad_det_has_prev_type = 0;
        g_pad_det_prev_type = PAD_LAYOUT_XBOX;
    }
    ReleaseSRWLockExclusive(&g_pad_lock);
}

const char *pad_button_name(PadButton b) {
    if (b < PAD_BTN_NONE || b >= PAD_BTN_COUNT) return "None";
    return k_buttons[b].canonical;
}

int pad_button_parse(const char *tok, PadButton *out) {
    if (!tok) return 0;
    while (*tok && isspace((unsigned char)*tok)) tok++;
    /* Unambiguous UTF-8 PlayStation face symbols */
    if (strncmp(tok, "\xe2\x9c\x95", 3) == 0 || /* ✕ */
        strncmp(tok, "\xe2\x95\xb3", 3) == 0 || /* ╳ */
        strncmp(tok, "\xc3\x97", 2) == 0) {     /* × */
        if (out) *out = PAD_BTN_A;
        return 1;
    }
    if (strncmp(tok, "\xe2\x97\x8b", 3) == 0) { /* ○ */
        if (out) *out = PAD_BTN_B;
        return 1;
    }
    if (strncmp(tok, "\xe2\x96\xa1", 3) == 0) { /* □ */
        if (out) *out = PAD_BTN_X;
        return 1;
    }
    if (strncmp(tok, "\xe2\x96\xb3", 3) == 0) { /* △ */
        if (out) *out = PAD_BTN_Y;
        return 1;
    }
    char norm[64];
    norm_tok(tok, norm, sizeof norm);
    if (!norm[0]) return 0;
    for (size_t i = 0; i < sizeof k_aliases / sizeof k_aliases[0]; i++) {
        if (strcmp(norm, k_aliases[i].norm) == 0) {
            if (out) *out = k_aliases[i].btn;
            return 1;
        }
    }
    return 0;
}

const char *pad_action_ini_key(PadAction a) {
    if (a < 0 || a >= PAD_ACT_COUNT) return "";
    return k_actions[a].ini_key;
}

const char *pad_action_label(PadAction a) {
    if (a < 0 || a >= PAD_ACT_COUNT) return "";
    return k_actions[a].label;
}

static int slot_pair_equal(PadButton k0, PadButton m0, PadButton k1, PadButton m1) {
    if (k0 == PAD_BTN_NONE && k1 == PAD_BTN_NONE) return 1;
    if (k0 == PAD_BTN_NONE || k1 == PAD_BTN_NONE) return 0;
    if (m0 == PAD_BTN_NONE && m1 == PAD_BTN_NONE) return k0 == k1;
    if (m0 == PAD_BTN_NONE || m1 == PAD_BTN_NONE) return 0;
    return (k0 == k1 && m0 == m1) || (k0 == m1 && m0 == k1);
}

void pad_config_format_slot(const PadConfig *cfg, PadAction a, int slot,
                            char *buf, size_t sz) {
    if (!buf || !sz) return;
    if (!cfg || a < 0 || a >= PAD_ACT_COUNT || (slot != 0 && slot != 1)) {
        snprintf(buf, sz, "None");
        return;
    }
    PadButton k = cfg->keys[a][slot];
    PadButton m = cfg->combo[a][slot];
    if (k == PAD_BTN_NONE) {
        snprintf(buf, sz, "None");
    } else if (m != PAD_BTN_NONE && m != k) {
        snprintf(buf, sz, "%s+%s", pad_button_name(m), pad_button_name(k));
    } else {
        snprintf(buf, sz, "%s", pad_button_name(k));
    }
}

void pad_config_format_slot_ui(const PadConfig *cfg, PadAction a, int slot,
                               char *buf, size_t sz) {
    if (!buf || !sz) return;
    if (!cfg || a < 0 || a >= PAD_ACT_COUNT || (slot != 0 && slot != 1)) {
        snprintf(buf, sz, "None");
        return;
    }
    PadLayout eff = pad_effective_layout(cfg);
    PadButton k = cfg->keys[a][slot];
    PadButton m = cfg->combo[a][slot];
    if (k == PAD_BTN_NONE) {
        snprintf(buf, sz, "None");
    } else if (m == PAD_BTN_FUNC) {
        snprintf(buf, sz, "功能键 + %s", pad_button_label(k, eff));
    } else if (m != PAD_BTN_NONE && m != k) {
        snprintf(buf, sz, "%s + %s", pad_button_label(m, eff), pad_button_label(k, eff));
    } else {
        snprintf(buf, sz, "%s", pad_button_label(k, eff));
    }
}

void pad_config_format_pair_ui(const PadConfig *cfg, PadButton btn, PadButton mod,
                               char *buf, size_t sz) {
    if (!buf || !sz) return;
    PadLayout eff = pad_effective_layout(cfg);
    if (mod != PAD_BTN_NONE && mod != btn) {
        if (mod == PAD_BTN_FUNC) {
            PadButton fn = cfg ? cfg->keys[PAD_ACT_FUNC][0] : PAD_BTN_LB;
            snprintf(buf, sz, "%s+%s", pad_button_label(fn, eff), pad_button_label(btn, eff));
        } else {
            snprintf(buf, sz, "%s+%s", pad_button_label(mod, eff), pad_button_label(btn, eff));
        }
    } else {
        snprintf(buf, sz, "%s", pad_button_label(btn, eff));
    }
}

void pad_config_format_action(const PadConfig *cfg, PadAction a, char *buf, size_t sz) {
    if (!buf || !sz) return;
    if (!cfg || a < 0 || a >= PAD_ACT_COUNT) {
        snprintf(buf, sz, "None");
        return;
    }
    PadButton k0 = cfg->keys[a][0], m0 = cfg->combo[a][0];
    PadButton k1 = cfg->keys[a][1], m1 = cfg->combo[a][1];
    char s0[32], s1[32];
    pad_config_format_slot(cfg, a, 0, s0, sizeof s0);
    pad_config_format_slot(cfg, a, 1, s1, sizeof s1);
    if (k0 != PAD_BTN_NONE && k1 != PAD_BTN_NONE && !slot_pair_equal(k0, m0, k1, m1)) {
        snprintf(buf, sz, "%s|%s", s0, s1);
    } else if (k0 != PAD_BTN_NONE) {
        snprintf(buf, sz, "%s", s0);
    } else if (k1 != PAD_BTN_NONE) {
        snprintf(buf, sz, "%s", s1);
    } else {
        snprintf(buf, sz, "None");
    }
}

void pad_config_defaults(PadConfig *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof *cfg);
    cfg->ini_version = PAD_INI_VERSION;
    cfg->enabled = 1;
    cfg->layout_mode = PAD_LAYOUT_AUTO;
    cfg->cam_sens = PAD_DEFAULT_CAM_SENS;
    cfg->aim_sens = PAD_DEFAULT_AIM_SENS;
    cfg->crouch_sens = PAD_DEFAULT_CROUCH_SENS;
    cfg->func_tap_ms = PAD_FUNC_TAP_MS_DEFAULT;
    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        cfg->keys[a][0] = k_actions[a].def1;
        cfg->combo[a][0] = k_actions[a].def_mod1;
        cfg->keys[a][1] = k_actions[a].def2;
        cfg->combo[a][1] = PAD_BTN_NONE;
    }
}

static int find_action_by_key(const char *key) {
    char norm[64];
    norm_tok(key, norm, sizeof norm);
    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        char anorm[64];
        norm_tok(k_actions[a].ini_key, anorm, sizeof anorm);
        if (strcmp(norm, anorm) == 0) return a;
    }
    return -1;
}

static int is_exempt_shared_pair(PadAction a, PadAction b, PadButton btn) {
    if (btn == PAD_BTN_B &&
        ((a == PAD_ACT_INTERACT && b == PAD_ACT_CROUCH) ||
         (a == PAD_ACT_CROUCH && b == PAD_ACT_INTERACT))) {
        return 1;
    }
    return 0;
}

static PadButton resolve_mod_phys(const PadConfig *cfg, PadButton m) {
    if (m == PAD_BTN_FUNC) {
        return cfg ? cfg->keys[PAD_ACT_FUNC][0] : PAD_BTN_NONE;
    }
    return m;
}

static int check_conflicts_ex(const PadConfig *cfg, PadAction *out_a, PadAction *out_b,
                              PadButton *out_btn, PadButton *out_mod) {
    for (int i = 0; i < PAD_ACT_COUNT; i++) {
        for (int si = 0; si < 2; si++) {
            PadButton bi = cfg->keys[i][si];
            PadButton mi = cfg->combo[i][si];
            if (bi == PAD_BTN_NONE || mi == PAD_BTN_NONE) continue;
            PadButton pmi = resolve_mod_phys(cfg, mi);
            if (pmi != PAD_BTN_NONE && pmi == bi) {
                if (out_a) *out_a = (PadAction)i;
                if (out_b) *out_b = (mi == PAD_BTN_FUNC) ? PAD_ACT_FUNC : (PadAction)i;
                if (out_btn) *out_btn = bi;
                if (out_mod) *out_mod = mi;
                return 1;
            }
        }
    }

    for (int i = 0; i < PAD_ACT_COUNT; i++) {
        for (int si = 0; si < 2; si++) {
            PadButton bi = cfg->keys[i][si];
            PadButton mi = cfg->combo[i][si];
            if (bi == PAD_BTN_NONE) continue;
            for (int j = i + 1; j < PAD_ACT_COUNT; j++) {
                for (int sj = 0; sj < 2; sj++) {
                    PadButton bj = cfg->keys[j][sj];
                    PadButton mj = cfg->combo[j][sj];
                    if (bj == PAD_BTN_NONE) continue;
                    if (mi == PAD_BTN_NONE && mj == PAD_BTN_NONE) {
                        if (bi == bj && !is_exempt_shared_pair((PadAction)i, (PadAction)j, bi)) {
                            if (out_a) *out_a = (PadAction)i;
                            if (out_b) *out_b = (PadAction)j;
                            if (out_btn) *out_btn = bi;
                            if (out_mod) *out_mod = PAD_BTN_NONE;
                            return 1;
                        }
                    } else if (mi != PAD_BTN_NONE && mj != PAD_BTN_NONE) {
                        PadButton pmi = resolve_mod_phys(cfg, mi);
                        PadButton pmj = resolve_mod_phys(cfg, mj);
                        if (pmi != PAD_BTN_NONE && pmj != PAD_BTN_NONE &&
                            slot_pair_equal(bi, pmi, bj, pmj)) {
                            if (out_a) *out_a = (PadAction)i;
                            if (out_b) *out_b = (PadAction)j;
                            if (out_btn) *out_btn = bi;
                            if (out_mod) *out_mod = pmi;
                            return 1;
                        }
                    }
                }
            }
        }
    }
    return 0;
}

static int parse_slot_token(const char *tok, PadButton *out_btn, PadButton *out_mod) {
    char buf[64];
    snprintf(buf, sizeof buf, "%s", tok ? tok : "");
    char *plus = strchr(buf, '+');
    if (!plus) {
        PadButton pb = PAD_BTN_NONE;
        if (!pad_button_parse(buf, &pb)) return 0;
        if (pb == PAD_BTN_FUNC) return 0;
        *out_btn = pb;
        *out_mod = PAD_BTN_NONE;
        return 1;
    }
    if (strchr(plus + 1, '+')) return 0;
    *plus = '\0';
    char *p1 = trim_s(buf);
    char *p2 = trim_s(plus + 1);
    if (!p1[0] || !p2[0]) return 0;
    PadButton b1 = PAD_BTN_NONE, b2 = PAD_BTN_NONE;
    if (!pad_button_parse(p1, &b1) || !pad_button_parse(p2, &b2)) return 0;
    if (b1 == PAD_BTN_NONE || b2 == PAD_BTN_NONE) return 0;
    if (b1 == PAD_BTN_FUNC && b2 == PAD_BTN_FUNC) return 0;
    if (b1 == PAD_BTN_FUNC) {
        *out_mod = PAD_BTN_FUNC;
        *out_btn = b2;
    } else if (b2 == PAD_BTN_FUNC) {
        *out_mod = PAD_BTN_FUNC;
        *out_btn = b1;
    } else if (b1 == b2) {
        *out_btn = b1;
        *out_mod = PAD_BTN_NONE;
    } else {
        *out_mod = b1;
        *out_btn = b2;
    }
    return 1;
}

static int parse_func_tap_ms(const char *val, int *out_ms) {
    if (!val || !val[0] || !out_ms) return 0;
    char *endp = NULL;
    long v = strtol(val, &endp, 10);
    if (endp == val || *trim_s(endp) != '\0') return 0;
    if (v < PAD_FUNC_TAP_MS_MIN) v = PAD_FUNC_TAP_MS_MIN;
    if (v > PAD_FUNC_TAP_MS_MAX) v = PAD_FUNC_TAP_MS_MAX;
    *out_ms = (int)v;
    return 1;
}

int pad_config_parse_text(const char *ini_text, const PadConfig *fallback,
                          PadConfig *out) {
    PadConfig parsed;
    pad_config_defaults(&parsed);
    parsed.ini_version = 0; /* 0 = absent in file */

    PadConfig safe_base;
    if (fallback) {
        safe_base = *fallback;
    } else {
        pad_config_defaults(&safe_base);
    }

    int saw_gamepad_sec = 0;
    int saw_pad_walk = 0;
    int saw_legacy_run_l3 = 0;
    int saw_legacy_dpad_switch = 0;

    if (ini_text && ini_text[0]) {
        char *copy = _strdup(ini_text);
        if (copy) {
            int in_gamepad = 0;
            int in_riseaim = 0;
            char *ctx = NULL;
            for (char *line = strtok_s(copy, "\r\n", &ctx);
                 line != NULL;
                 line = strtok_s(NULL, "\r\n", &ctx)) {
                char *s = trim_s(line);
                if (!s[0] || s[0] == ';' || s[0] == '#') continue;
                if (s[0] == '[') {
                    char *end = strchr(s, ']');
                    if (end) {
                        *end = '\0';
                        char sec[64];
                        norm_tok(s + 1, sec, sizeof sec);
                        in_gamepad = (strcmp(sec, "gamepad") == 0);
                        in_riseaim = (strcmp(sec, "riseaim") == 0);
                        if (in_gamepad) saw_gamepad_sec = 1;
                    }
                    continue;
                }
                if (!in_gamepad && !in_riseaim) continue;

                char *eq = strchr(s, '=');
                if (!eq) continue;
                *eq = '\0';
                char *key = trim_s(s);
                char *val = trim_s(eq + 1);
                char *cmt = strpbrk(val, ";#");
                if (cmt) {
                    *cmt = '\0';
                    val = trim_s(val);
                }

                char knorm[64];
                norm_tok(key, knorm, sizeof knorm);
                if (strcmp(knorm, "padfunctapms") == 0 ||
                    strcmp(knorm, "functapms") == 0 ||
                    strcmp(knorm, "lbtapms") == 0) {
                    int ms = PAD_FUNC_TAP_MS_DEFAULT;
                    if (parse_func_tap_ms(val, &ms)) {
                        parsed.func_tap_ms = ms;
                    } else {
                        riseaim_log("[riseaim/pad] ERROR invalid %s '%s' -> keeping default %d\n",
                                    key, val, PAD_FUNC_TAP_MS_DEFAULT);
                        parsed.func_tap_ms = PAD_FUNC_TAP_MS_DEFAULT;
                        parsed.has_error = 1;
                        parsed.status_is_err = 1;
                        snprintf(parsed.status_msg, sizeof parsed.status_msg,
                                 "Invalid %s: %s", key, val);
                    }
                    continue;
                }
                if (!in_gamepad) continue;
                if (strcmp(knorm, "iniversion") == 0) {
                    parsed.ini_version = atoi(val);
                    continue;
                }
                if (strcmp(knorm, "enabled") == 0 || strcmp(knorm, "enable") == 0) {
                    parsed.enabled = (atoi(val) != 0) ? 1 : 0;
                    continue;
                }
                if (strcmp(knorm, "padlayout") == 0) {
                    PadLayout lm = PAD_LAYOUT_AUTO;
                    if (pad_layout_parse(val, &lm)) {
                        parsed.layout_mode = lm;
                    } else {
                        riseaim_log("[riseaim/pad] ERROR invalid pad_layout '%s' -> fallback auto\n", val);
                        parsed.layout_mode = PAD_LAYOUT_AUTO;
                        parsed.has_error = 1;
                        parsed.status_is_err = 1;
                        snprintf(parsed.status_msg, sizeof parsed.status_msg,
                                 "Invalid pad_layout: %s", val);
                    }
                    continue;
                }
                if (strcmp(knorm, "menuposx") == 0) {
                    char *endp = NULL;
                    long v = strtol(val, &endp, 10);
                    if (endp != val && *trim_s(endp) == '\0') {
                        parsed.menu_pos_x = (int)v;
                        parsed.has_menu_pos |= 1;
                    }
                    continue;
                }
                if (strcmp(knorm, "menuposy") == 0) {
                    char *endp = NULL;
                    long v = strtol(val, &endp, 10);
                    if (endp != val && *trim_s(endp) == '\0') {
                        parsed.menu_pos_y = (int)v;
                        parsed.has_menu_pos |= 2;
                    }
                    continue;
                }
                if (strcmp(knorm, "padwalk") == 0) {
                    saw_pad_walk = 1;
                    continue;
                }
                if (strcmp(knorm, "padfollowgameopts") == 0) {
                    /* Ignored cleanly in takeover mode */
                    continue;
                }
                if (strcmp(knorm, "padcamsens") == 0) {
                    char *endp = NULL;
                    float v = strtof(val, &endp);
                    if (endp != val && *trim_s(endp) == '\0' && isfinite(v)) {
                        parsed.cam_sens = pad_sens_clamp(v);
                    }
                    continue;
                }
                if (strcmp(knorm, "padaimsens") == 0) {
                    char *endp = NULL;
                    float v = strtof(val, &endp);
                    if (endp != val && *trim_s(endp) == '\0' && isfinite(v)) {
                        parsed.aim_sens = pad_sens_clamp(v);
                    }
                    continue;
                }
                if (strcmp(knorm, "padcrouchsens") == 0) {
                    char *endp = NULL;
                    float v = strtof(val, &endp);
                    if (endp != val && *trim_s(endp) == '\0' && isfinite(v)) {
                        parsed.crouch_sens = pad_sens_clamp(v);
                    }
                    continue;
                }

                int act = find_action_by_key(key);
                if (act < 0) {
                    riseaim_log("[riseaim/pad] ERROR unknown key '%s' in [Gamepad] -> ignored\n", key);
                    parsed.has_error = 1;
                    parsed.status_is_err = 1;
                    snprintf(parsed.status_msg, sizeof parsed.status_msg,
                             "Invalid INI key: %s", key);
                    continue;
                }

                if (!val[0]) {
                    parsed.keys[act][0] = PAD_BTN_NONE;
                    parsed.keys[act][1] = PAD_BTN_NONE;
                    parsed.combo[act][0] = PAD_BTN_NONE;
                    parsed.combo[act][1] = PAD_BTN_NONE;
                    continue;
                }

                PadButton parsed_slots[2] = {PAD_BTN_NONE, PAD_BTN_NONE};
                PadButton parsed_mods[2] = {PAD_BTN_NONE, PAD_BTN_NONE};
                int nslots = 0;
                int saw_none = 0;
                int saw_invalid = 0;
                char vcopy[128];
                snprintf(vcopy, sizeof vcopy, "%s", val);
                char *pctx = NULL;
                for (char *tok = strtok_s(vcopy, "|,", &pctx);
                     tok != NULL;
                     tok = strtok_s(NULL, "|,", &pctx)) {
                    char *t = trim_s(tok);
                    if (!t[0]) continue;
                    PadButton pb = PAD_BTN_NONE, pm = PAD_BTN_NONE;
                    if (!parse_slot_token(t, &pb, &pm) ||
                        (act == PAD_ACT_FUNC && pm != PAD_BTN_NONE)) {
                        riseaim_log("[riseaim/pad] ERROR invalid key token '%s' for %s -> ignored (safe fallback)\n",
                                    t, k_actions[act].ini_key);
                        parsed.has_error = 1;
                        parsed.status_is_err = 1;
                        snprintf(parsed.status_msg, sizeof parsed.status_msg,
                                 "Invalid key '%s' on %s", t, k_actions[act].ini_key);
                        saw_invalid = 1;
                        continue;
                    }
                    if (pb == PAD_BTN_NONE) {
                        saw_none = 1;
                        continue;
                    }
                    if (nslots == 1 && slot_pair_equal(parsed_slots[0], parsed_mods[0], pb, pm)) continue;
                    if (nslots < 2) {
                        parsed_slots[nslots] = pb;
                        parsed_mods[nslots] = pm;
                        nslots++;
                    } else {
                        riseaim_log("[riseaim/pad] ERROR >2 keys on %s ('%s') -> extra ignored\n",
                                    k_actions[act].ini_key, t);
                        parsed.has_error = 1;
                    }
                }

                if (nslots > 0) {
                    parsed.keys[act][0] = parsed_slots[0];
                    parsed.keys[act][1] = parsed_slots[1];
                    parsed.combo[act][0] = parsed_mods[0];
                    parsed.combo[act][1] = parsed_mods[1];
                } else if (saw_none && !saw_invalid) {
                    parsed.keys[act][0] = PAD_BTN_NONE;
                    parsed.keys[act][1] = PAD_BTN_NONE;
                    parsed.combo[act][0] = PAD_BTN_NONE;
                    parsed.combo[act][1] = PAD_BTN_NONE;
                } else {
                    parsed.keys[act][0] = k_actions[act].def1;
                    parsed.keys[act][1] = k_actions[act].def2;
                    parsed.combo[act][0] = k_actions[act].def_mod1;
                    parsed.combo[act][1] = PAD_BTN_NONE;
                }

                /* Detect legacy v1.1.0 / v1.1.1 signatures */
                if (act == PAD_ACT_RUN &&
                    ((parsed.keys[act][0] == PAD_BTN_L3 && parsed.combo[act][0] == PAD_BTN_NONE) ||
                     (parsed.keys[act][1] == PAD_BTN_L3 && parsed.combo[act][1] == PAD_BTN_NONE))) {
                    saw_legacy_run_l3 = 1;
                }
                if ((act == PAD_ACT_AMMO_UP || act == PAD_ACT_AMMO_DOWN ||
                     act == PAD_ACT_ITEM_LEFT || act == PAD_ACT_ITEM_RIGHT) &&
                    is_dpad_btn(parsed.keys[act][0]) && parsed.combo[act][0] == PAD_BTN_NONE) {
                    saw_legacy_dpad_switch = 1;
                }
            }
            free(copy);
        }
    }

    parsed.has_menu_pos = (parsed.has_menu_pos == 3) ? 1 : 0;

    /* Auto-migrate legacy v1.1.0/v1.1.1 configs (ini_version < 3) to Rise defaults.
       IMPORTANT: Preserve v1.1.3/v1.1.4 (ini_version >= 3) custom keybinds & sensitivities. */
    if (saw_gamepad_sec && parsed.ini_version < 3 &&
        (saw_pad_walk || saw_legacy_run_l3 || saw_legacy_dpad_switch ||
         (parsed.ini_version > 0 && parsed.ini_version < 3))) {
        int keep_en = parsed.enabled;
        PadLayout keep_layout = parsed.layout_mode;
        int keep_has_pos = parsed.has_menu_pos;
        int keep_x = parsed.menu_pos_x;
        int keep_y = parsed.menu_pos_y;
        float keep_cam = parsed.cam_sens;
        float keep_aim = parsed.aim_sens;
        float keep_crouch = parsed.crouch_sens;
        int keep_tap_ms = parsed.func_tap_ms;
        pad_config_defaults(&parsed);
        parsed.enabled = keep_en;
        parsed.layout_mode = keep_layout;
        parsed.has_menu_pos = keep_has_pos;
        parsed.menu_pos_x = keep_x;
        parsed.menu_pos_y = keep_y;
        parsed.cam_sens = keep_cam;
        parsed.aim_sens = keep_aim;
        parsed.crouch_sens = keep_crouch;
        parsed.func_tap_ms = keep_tap_ms;
        parsed.ini_version = PAD_INI_VERSION;
        parsed.migrated_from_legacy = 1;
        snprintf(parsed.status_msg, sizeof parsed.status_msg,
                 "已自动迁移旧版键位至 v1.1.5 崛起默认 (ini_version=%d)", PAD_INI_VERSION);
        riseaim_log("[riseaim/pad] migrated v1.1.0 keys -> v1.1.5 defaults (ini_version=%d pad_walk=%d run_l3=%d dpad_sw=%d)\n",
                    PAD_INI_VERSION, saw_pad_walk, saw_legacy_run_l3, saw_legacy_dpad_switch);
    } else if (parsed.ini_version < PAD_INI_VERSION) {
        parsed.ini_version = PAD_INI_VERSION;
    }

    PadAction ca = PAD_ACT_AIM, cb = PAD_ACT_AIM;
    PadButton cbtn = PAD_BTN_NONE, cmod = PAD_BTN_NONE;
    if (check_conflicts_ex(&parsed, &ca, &cb, &cbtn, &cmod)) {
        PadLayout ceff = pad_effective_layout(&parsed);
        char cdesc[48];
        if (cmod != PAD_BTN_NONE) {
            snprintf(cdesc, sizeof cdesc, "%s+%s", pad_button_label(cmod, ceff), pad_button_label(cbtn, ceff));
        } else {
            snprintf(cdesc, sizeof cdesc, "%s", pad_button_label(cbtn, ceff));
        }
        riseaim_log("[riseaim/pad] CONFLICT key=%s bound to both %s and %s -> rejecting conflicting [Gamepad] config\n",
                    cdesc, k_actions[ca].ini_key, k_actions[cb].ini_key);
        if (out) {
            *out = safe_base;
            out->has_conflict = 1;
            out->has_error = 1;
            out->status_is_err = 1;
            snprintf(out->status_msg, sizeof out->status_msg,
                     "CONFLICT: %s bound to %s & %s (rejected)",
                     cdesc, k_actions[ca].ini_key, k_actions[cb].ini_key);
        }
        return 0;
    }

    if (out) {
        *out = parsed;
    }
    return 1;
}

size_t pad_config_format_section(const PadConfig *cfg, char *buf, size_t sz) {
    if (!buf || !sz) return 0;
    size_t pos = 0;
    int w = snprintf(buf + pos, sz - pos,
                     "[Gamepad]\nini_version=%d\nenabled=%d\npad_layout=%s\n",
                     PAD_INI_VERSION, cfg ? cfg->enabled : 1,
                     pad_layout_ini_name(cfg ? cfg->layout_mode : PAD_LAYOUT_AUTO));
    if (w > 0) pos += (size_t)w;
    for (int a = 0; a < PAD_ACT_COUNT && pos + 1 < sz; a++) {
        char v[64];
        pad_config_format_action(cfg, (PadAction)a, v, sizeof v);
        w = snprintf(buf + pos, sz - pos, "%s=%s\n", k_actions[a].ini_key, v);
        if (w > 0) pos += (size_t)w;
    }
    if (pos + 1 < sz) {
        float cs = cfg ? pad_sens_clamp(cfg->cam_sens) : PAD_DEFAULT_CAM_SENS;
        float as = cfg ? pad_sens_clamp(cfg->aim_sens) : PAD_DEFAULT_AIM_SENS;
        float crs = cfg ? pad_sens_clamp(cfg->crouch_sens) : PAD_DEFAULT_CROUCH_SENS;
        int tap_ms = cfg ? cfg->func_tap_ms : PAD_FUNC_TAP_MS_DEFAULT;
        if (tap_ms < PAD_FUNC_TAP_MS_MIN) tap_ms = PAD_FUNC_TAP_MS_MIN;
        if (tap_ms > PAD_FUNC_TAP_MS_MAX) tap_ms = PAD_FUNC_TAP_MS_MAX;
        w = snprintf(buf + pos, sz - pos,
                     "pad_cam_sens=%.2f\npad_aim_sens=%.2f\npad_crouch_sens=%.2f\npad_func_tap_ms=%d\n",
                     (double)cs, (double)as, (double)crs, tap_ms);
        if (w > 0) pos += (size_t)w;
    }
    if (cfg && cfg->has_menu_pos && pos + 1 < sz) {
        w = snprintf(buf + pos, sz - pos,
                     "menu_pos_x=%d\nmenu_pos_y=%d\n",
                     cfg->menu_pos_x, cfg->menu_pos_y);
        if (w > 0) pos += (size_t)w;
    }
    return pos;
}

size_t pad_config_format_full_default_ini(char *buf, size_t sz) {
    if (!buf || !sz) return 0;
    PadConfig def;
    pad_config_defaults(&def);
    size_t hlen = strlen(k_default_riseaim_header);
    if (hlen >= sz) return 0;
    memcpy(buf, k_default_riseaim_header, hlen);
    size_t slen = pad_config_format_section(&def, buf + hlen, sz - hlen);
    return hlen + slen;
}

static char *read_file_text(const char *path) {
    if (!path || !path[0]) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz < 0 || sz > (1 << 20) || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t got = sz > 0 ? fread(buf, 1, (size_t)sz, f) : 0;
    buf[got] = '\0';
    fclose(f);
    return buf;
}

static void refresh_attr_locked(void) {
    if (!g_ini_path[0]) {
        g_last_attr_valid = 0;
        return;
    }
    g_last_attr_valid = GetFileAttributesExA(g_ini_path, GetFileExInfoStandard, &g_last_attr) ? 1 : 0;
}

static int write_full_default_ini_locked(void) {
    if (!g_ini_path[0]) return 0;
    char full[4096];
    size_t n = pad_config_format_full_default_ini(full, sizeof full);
    if (n == 0) return 0;
    FILE *f = fopen(g_ini_path, "wb");
    if (!f) return 0;
    size_t wr = fwrite(full, 1, n, f);
    fclose(f);
    InterlockedExchange(&g_ini_deleted, 0);
    refresh_attr_locked();
    return wr == n;
}

static int save_ini_locked(const PadConfig *cfg) {
    if (!g_ini_path[0]) return 0;
    char section[2048];
    pad_config_format_section(cfg, section, sizeof section);

    char *old = read_file_text(g_ini_path);
    size_t out_cap = (old ? strlen(old) : strlen(k_default_riseaim_header)) + sizeof section + 128;
    char *out = (char *)malloc(out_cap);
    if (!out) {
        free(old);
        return 0;
    }
    size_t pos = 0;
    int replaced = 0;

    if (old) {
        int in_gamepad = 0;
        const char *p = old;
        while (*p) {
            const char *eol = p;
            while (*eol && *eol != '\r' && *eol != '\n') eol++;
            const char *next = eol;
            if (*next == '\r') next++;
            if (*next == '\n') next++;

            size_t len = (size_t)(eol - p);
            char tmp[512];
            size_t cpy = len < sizeof tmp - 1 ? len : sizeof tmp - 1;
            memcpy(tmp, p, cpy);
            tmp[cpy] = '\0';
            char *tr = trim_s(tmp);

            if (tr[0] == '[') {
                char *rb = strchr(tr, ']');
                char sec[64] = "";
                if (rb) {
                    *rb = '\0';
                    norm_tok(tr + 1, sec, sizeof sec);
                }
                if (strcmp(sec, "gamepad") == 0) {
                    in_gamepad = 1;
                    if (!replaced) {
                        size_t slen = strlen(section);
                        memcpy(out + pos, section, slen);
                        pos += slen;
                        replaced = 1;
                    }
                    p = next;
                    continue;
                } else {
                    in_gamepad = 0;
                }
            }

            if (!in_gamepad) {
                memcpy(out + pos, p, (size_t)(next - p));
                pos += (size_t)(next - p);
            }
            p = next;
        }
        free(old);
    } else {
        size_t hlen = strlen(k_default_riseaim_header);
        memcpy(out + pos, k_default_riseaim_header, hlen);
        pos += hlen;
    }

    if (!replaced) {
        if (pos > 0 && out[pos - 1] != '\n') {
            out[pos++] = '\n';
        }
        if (pos > 1 && !(out[pos - 1] == '\n' && out[pos - 2] == '\n')) {
            out[pos++] = '\n';
        }
        size_t slen = strlen(section);
        memcpy(out + pos, section, slen);
        pos += slen;
    }

    FILE *f = fopen(g_ini_path, "wb");
    if (!f) {
        free(out);
        return 0;
    }
    size_t wr = fwrite(out, 1, pos, f);
    fclose(f);
    free(out);
    InterlockedExchange(&g_ini_deleted, 0);
    refresh_attr_locked();
    return wr == pos;
}

/* ---- Game Options & Ownership Evaluation ---- */

int pad_gameopts_compute_dpad_is_cam(uint8_t ctrl_type, uint8_t rstick_act) {
    switch (ctrl_type) {
    case 0: return rstick_act != 0 ? 1 : 0; /* Type 1: default 0=arts, 1=camera */
    case 1: return rstick_act == 0 ? 1 : 0; /* Type 2: default 0=camera */
    case 2: return 1;                       /* Type 3: always camera */
    case 3: return rstick_act == 0 ? 1 : 0; /* Type 4: default 0=camera, 1=arts */
    default: return 0;
    }
}

static const char *terrain_label(uint8_t v) {
    switch (v) {
    case 0: return "OFF";
    case 1: return "半自动";
    case 2: return "自动";
    default: return "类型";
    }
}

void pad_eval_ownership(const PadConfig *cfg, const RiseGameOpts *opts,
                        RiseOwnership *out, int log_overrides) {
    if (!out) return;
    memset(out, 0, sizeof *out);

    PadConfig def;
    if (!cfg) {
        pad_config_defaults(&def);
        cfg = &def;
    }
    RiseGameOpts def_opts;
    if (!opts) {
        memset(&def_opts, 0, sizeof def_opts);
        opts = &def_opts;
    }

    int taken = 0;
    /* 1..9 core individual actions */
    static const PadAction k_indiv[] = {
        PAD_ACT_AIM, PAD_ACT_SHOOT, PAD_ACT_SHEATHE, PAD_ACT_RELOAD,
        PAD_ACT_DODGE, PAD_ACT_INTERACT, PAD_ACT_CROUCH, PAD_ACT_SNEAK,
        PAD_ACT_LOCK, PAD_ACT_ART1, PAD_ACT_ART2, PAD_ACT_ART3, PAD_ACT_RUN
    };
    for (size_t i = 0; i < sizeof k_indiv / sizeof k_indiv[0]; i++) {
        if (cfg->keys[k_indiv[i]][0] != PAD_BTN_NONE) taken++;
    }
    /* Function combo group counts as 1 item in the 14-item summary */
    if (cfg->keys[PAD_ACT_FUNC][0] != PAD_BTN_NONE ||
        cfg->keys[PAD_ACT_AMMO_UP][0] != PAD_BTN_NONE ||
        cfg->keys[PAD_ACT_AMMO_DOWN][0] != PAD_BTN_NONE ||
        cfg->keys[PAD_ACT_ITEM_LEFT][0] != PAD_BTN_NONE ||
        cfg->keys[PAD_ACT_ITEM_RIGHT][0] != PAD_BTN_NONE) {
        taken++;
    }
    int chat_bound = (cfg->keys[PAD_ACT_CHAT][0] != PAD_BTN_NONE);
    if (chat_bound) taken++;
    out->taken_count = taken;

    PadLayout eff = pad_effective_layout(cfg);
    int dpad_cam = opts->valid ? opts->dpad_is_cam : 0;
    const char *dpad_cn = dpad_cam ? "视角" : "狩技";
    const char *dpad_en = dpad_cam ? "camera" : "arts";
    const char *chat_key = (opts->valid && opts->ctrl_type == 1) ? "-" :
                           (opts->valid && opts->lr_act != 0) ? "R" : "ZR";
    const char *chat_ui_key = chat_key;
    if (eff == PAD_LAYOUT_SWITCH) {
        chat_ui_key = (opts->valid && opts->ctrl_type == 1) ? pad_layout_menu_back_label(eff) :
                      (opts->valid && opts->lr_act != 0) ? "R" : "ZR";
    } else if (eff == PAD_LAYOUT_PS4) {
        chat_ui_key = (opts->valid && opts->ctrl_type == 1) ? pad_layout_menu_back_label(eff) :
                      (opts->valid && opts->lr_act != 0) ? "R1" : "R2";
    }

    snprintf(out->taken_ui, sizeof out->taken_ui,
             "接管控件：%d 项（瞄准/射击/收刀/装填/翻滚/交互/蹲射/蹲下/锁定/功能键组合/狩技1-3/奔跑%s）",
             taken, chat_bound ? "/聊天" : "");

    if (!chat_bound) {
        if (eff == PAD_LAYOUT_XBOX) {
            snprintf(out->native_kept_ui, sizeof out->native_kept_ui,
                     "保留原生：聊天(%s)、方向键(%s)、+键", chat_key, dpad_cn);
        } else {
            snprintf(out->native_kept_ui, sizeof out->native_kept_ui,
                     "保留原生：聊天(%s)、方向键(%s)、菜单(%s)",
                     chat_ui_key, dpad_cn, pad_layout_menu_pair_label(eff));
        }
        snprintf(out->native_kept_log, sizeof out->native_kept_log,
                 "chat(%s),dpad(%s),pluskey", chat_key, dpad_en);
    } else {
        if (eff == PAD_LAYOUT_XBOX) {
            snprintf(out->native_kept_ui, sizeof out->native_kept_ui,
                     "保留原生：方向键(%s)、+键", dpad_cn);
        } else {
            snprintf(out->native_kept_ui, sizeof out->native_kept_ui,
                     "保留原生：方向键(%s)、菜单(%s)",
                     dpad_cn, pad_layout_menu_pair_label(eff));
        }
        snprintf(out->native_kept_log, sizeof out->native_kept_log,
                 "dpad(%s),pluskey", dpad_en);
    }

    if (opts->valid) {
        snprintf(out->gameopt_log, sizeof out->gameopt_log,
                 "操作类型=类型%u 十字键动作=%s 目标视角操作=类型%u 目标视角动作=类型%u 视角依地形调整=%s 光晕=%s +键动作=类型%u LR键动作=类型%u R摇杆动作=类型%u",
                 (unsigned)(opts->ctrl_type + 1u), dpad_cn,
                 (unsigned)(opts->target_cam_ctrl + 1u), (unsigned)(opts->target_cam_act + 1u),
                 terrain_label(opts->cam_terrain), opts->bloom == 0u ? "ON" : "OFF",
                 (unsigned)(opts->plus_act + 1u), (unsigned)(opts->lr_act + 1u),
                 (unsigned)(opts->rstick_act + 1u));
        snprintf(out->gameopt_ui, sizeof out->gameopt_ui,
                 "游戏选项(只读)：操作类型=类型%u ｜ 方向键=%s ｜ 目标视角=类型%u/类型%u ｜ 地形=%s ｜ +键=类型%u ｜ L/R=类型%u ｜ R摇杆=类型%u",
                 (unsigned)(opts->ctrl_type + 1u), dpad_cn,
                 (unsigned)(opts->target_cam_ctrl + 1u), (unsigned)(opts->target_cam_act + 1u),
                 terrain_label(opts->cam_terrain),
                 (unsigned)(opts->plus_act + 1u), (unsigned)(opts->lr_act + 1u),
                 (unsigned)(opts->rstick_act + 1u));
    } else {
        snprintf(out->gameopt_log, sizeof out->gameopt_log, "waiting_guest_options");
        snprintf(out->gameopt_ui, sizeof out->gameopt_ui, "游戏选项(只读)：等待进入游戏读取...");
    }

    /* Check user overrides against game native bindings (Mod always takes priority) */
    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        for (int s = 0; s < 2; s++) {
            PadButton k = cfg->keys[a][s];
            PadButton m = cfg->combo[a][s];
            if (k == PAD_BTN_NONE) continue;
            PadButton pm = resolve_mod_phys(cfg, m);

            /* 1. ZL (LT) + face button chord overlaps Type 3 native Hunter Arts (ZL+X/A/B) */
            if (pm != PAD_BTN_NONE &&
                ((pm == PAD_BTN_LT && is_face_btn(k)) || (k == PAD_BTN_LT && is_face_btn(pm)))) {
                PadButton face = (pm == PAD_BTN_LT) ? k : pm;
                if (!opts->valid || opts->ctrl_type == 2) {
                    out->action_override[a] = 1;
                    out->override_count++;
                    snprintf(out->action_note[a], sizeof out->action_note[a],
                             "已覆盖原生: arts(%s+%s)（Mod优先）",
                             pad_button_label(PAD_BTN_LT, eff), pad_button_label(face, eff));
                    if (log_overrides) {
                        riseaim_log("[riseaim/own] override native=arts(ZL+%s) action=%s\n",
                                    pad_button_name(face), k_actions[a].ini_key);
                        riseaim_log("[riseaim/pad] CONFLICT-GAMEOPT key=%s+%s native=arts(ZL+%s) action=%s (mod takes priority)\n",
                                    pad_button_label(PAD_BTN_LT, eff), pad_button_label(face, eff),
                                    pad_button_name(face), k_actions[a].ini_key);
                    }
                    break;
                }
            }

            /* 2. Bare D-Pad overlaps native D-Pad Hunter Arts (Type 1) or Camera (Type 2/3) */
            if (m == PAD_BTN_NONE && is_dpad_btn(k)) {
                out->action_override[a] = 1;
                out->override_count++;
                snprintf(out->action_note[a], sizeof out->action_note[a],
                         "已覆盖原生: %s(%s)（Mod优先）", dpad_cn, pad_button_label(k, eff));
                if (log_overrides) {
                    riseaim_log("[riseaim/own] override native=%s(%s) action=%s\n",
                                dpad_en, pad_button_label(k, eff), k_actions[a].ini_key);
                    riseaim_log("[riseaim/pad] CONFLICT-GAMEOPT key=%s native=%s action=%s (mod takes priority)\n",
                                pad_button_label(k, eff), dpad_en, k_actions[a].ini_key);
                }
                break;
            }
        }
    }

    /* 3. Warn if any Hunter Art is bound on the Function key / LB (overlaps CraftWheel & LB item/ammo combos) */
    for (int a = PAD_ACT_ART1; a <= PAD_ACT_ART3 && !out->art_on_func_warn; a++) {
        for (int s = 0; s < 2; s++) {
            PadButton k = cfg->keys[a][s];
            PadButton m = cfg->combo[a][s];
            if (k == PAD_BTN_NONE || m == PAD_BTN_NONE) continue;
            PadButton pm = resolve_mod_phys(cfg, m);
            int on_func = (m == PAD_BTN_FUNC) ||
                          (pm != PAD_BTN_NONE &&
                           (pm == cfg->keys[PAD_ACT_FUNC][0] ||
                            (cfg->keys[PAD_ACT_FUNC][1] != PAD_BTN_NONE && pm == cfg->keys[PAD_ACT_FUNC][1]) ||
                            pm == PAD_BTN_LB));
            if (on_func) {
                out->art_on_func_warn = 1;
                snprintf(out->art_func_warn_ui, sizeof out->art_func_warn_ui,
                         "狩技绑定在功能键上，与快捷轮盘/切道具重叠，建议改用 %s+%s/%s/%s",
                         pad_button_label(PAD_BTN_RB, eff), pad_button_label(PAD_BTN_X, eff),
                         pad_button_label(PAD_BTN_Y, eff), pad_button_label(PAD_BTN_B, eff));
                if (log_overrides) {
                    riseaim_log("[riseaim/pad] WARN %s (action=%s)\n",
                                out->art_func_warn_ui, k_actions[a].ini_key);
                }
                break;
            }
        }
    }
}

int pad_gameopts_poll(RiseGameOpts *out) {
    RiseGameOpts cur;
    memset(&cur, 0, sizeof cur);

    static uint32_t s_cached_opt_sym, s_cached_gc_sym;
    static uint32_t s_cached_opt, s_cached_gc;
    static uint64_t s_cache_expire_ms;
    uint64_t now_ms = GetTickCount64();

    if (g_riseaim_syms.options && g_riseaim_syms.game_ctx) {
        int ptrs_ok = (now_ms < s_cache_expire_ms &&
                       s_cached_opt_sym == g_riseaim_syms.options &&
                       s_cached_gc_sym == g_riseaim_syms.game_ctx);
        if (!ptrs_ok) {
            ptrs_ok = guest_readable_pc(g_riseaim_syms.options, 4) &&
                      guest_readable_pc(g_riseaim_syms.game_ctx, 4);
        }
        if (ptrs_ok) {
            uint32_t opt = G_LD32(g_riseaim_syms.options);
            uint32_t gc = G_LD32(g_riseaim_syms.game_ctx);
            int structs_ok = (now_ms < s_cache_expire_ms &&
                              opt == s_cached_opt && gc == s_cached_gc &&
                              sane_guest_pc(opt) && sane_guest_pc(gc));
            if (!structs_ok && sane_guest_pc(opt) && sane_guest_pc(gc)) {
                structs_ok = guest_readable_pc(opt + OPT_MINUS_SWAP, 1) &&
                             guest_readable_pc(opt + OPT_CTRL_TYPE, 4) &&
                             guest_readable_pc(gc + GCTX_TCAM_CTRL, 6);
                if (structs_ok) {
                    s_cached_opt_sym = g_riseaim_syms.options;
                    s_cached_gc_sym = g_riseaim_syms.game_ctx;
                    s_cached_opt = opt;
                    s_cached_gc = gc;
                    s_cache_expire_ms = now_ms + 1000ull;
                }
            }
            if (structs_ok) {
                cur.valid = 1;
                cur.ctrl_type = G_LD8(opt + OPT_CTRL_TYPE);
                cur.plus_act = G_LD8(opt + OPT_PLUS_ACT);
                cur.lr_act = G_LD8(opt + OPT_LR_ACT);
                cur.rstick_act = G_LD8(opt + OPT_RSTICK_ACT);
                cur.minus_swap = G_LD8(opt + OPT_MINUS_SWAP);
                cur.target_cam_ctrl = G_LD8(gc + GCTX_TCAM_CTRL);
                cur.target_cam_act = G_LD8(gc + GCTX_TCAM_ACT);
                cur.cam_terrain = G_LD8(gc + GCTX_TERRAIN);
                cur.bloom = G_LD8(gc + GCTX_BLOOM);
                cur.dpad_is_cam = pad_gameopts_compute_dpad_is_cam(cur.ctrl_type, cur.rstick_act);
            }
        }
    }

    if (!cur.valid) {
        if (out) pad_gameopts_get(out);
        return 0;
    }

    AcquireSRWLockShared(&g_pad_lock);
    int unchanged = g_gameopts_logged && memcmp(&g_gameopts, &cur, sizeof cur) == 0;
    ReleaseSRWLockShared(&g_pad_lock);
    if (unchanged) {
        if (out) *out = cur;
        return 1;
    }

    int first_log = 0;
    int changed = 0;
    uint8_t old_type = 0;
    PadConfig cfg_snap;

    AcquireSRWLockExclusive(&g_pad_lock);
    if (!g_gameopts_logged) {
        first_log = 1;
        g_gameopts_logged = 1;
        g_gameopts = cur;
        InterlockedIncrement(&g_gameopts_gen);
    } else if (memcmp(&g_gameopts, &cur, sizeof cur) != 0) {
        changed = 1;
        old_type = g_gameopts.ctrl_type;
        g_gameopts = cur;
        InterlockedIncrement(&g_gameopts_gen);
    }
    cfg_snap = g_cfg;
    ReleaseSRWLockExclusive(&g_pad_lock);

    if (first_log || changed) {
        RiseOwnership own;
        pad_eval_ownership(&cfg_snap, &cur, &own, 1);
        if (changed && old_type != cur.ctrl_type) {
            riseaim_log("[riseaim/gameopt] type %u -> %u, ownership summary updated\n",
                        (unsigned)(old_type + 1u), (unsigned)(cur.ctrl_type + 1u));
        }
        riseaim_log("[riseaim/gameopt] %s\n", own.gameopt_log);
        riseaim_log("[riseaim/own] taken=%d native_kept=%s\n", own.taken_count, own.native_kept_log);
    }

    if (out) *out = cur;
    return 1;
}

void pad_gameopts_get(RiseGameOpts *out) {
    if (!out) return;
    AcquireSRWLockShared(&g_pad_lock);
    *out = g_gameopts;
    ReleaseSRWLockShared(&g_pad_lock);
}

void pad_gameopts_set_for_test(const RiseGameOpts *opts) {
    AcquireSRWLockExclusive(&g_pad_lock);
    if (opts) {
        g_gameopts = *opts;
        g_gameopts.dpad_is_cam = pad_gameopts_compute_dpad_is_cam(g_gameopts.ctrl_type, g_gameopts.rstick_act);
        g_gameopts_logged = opts->valid ? 1 : 0;
    } else {
        memset(&g_gameopts, 0, sizeof g_gameopts);
        g_gameopts_logged = 0;
    }
    InterlockedIncrement(&g_gameopts_gen);
    ReleaseSRWLockExclusive(&g_pad_lock);
}

/* ---- Logging & Disk Lifecycle ---- */

static void log_active_summary(const PadConfig *cfg, const char *tag) {
    char shoot_s[32], aim_s[32], sheathe_s[32], reload_s[32], dodge_s[32], interact_s[32], crouch_s[32];
    char sneak_s[32], lock_s[32], func_s[32], run_s[32];
    char au_s[32], ad_s[32], il_s[32], ir_s[32], a1_s[32], a2_s[32], a3_s[32], chat_s[32];
    pad_config_format_action(cfg, PAD_ACT_SHOOT, shoot_s, sizeof shoot_s);
    pad_config_format_action(cfg, PAD_ACT_AIM, aim_s, sizeof aim_s);
    pad_config_format_action(cfg, PAD_ACT_SHEATHE, sheathe_s, sizeof sheathe_s);
    pad_config_format_action(cfg, PAD_ACT_RELOAD, reload_s, sizeof reload_s);
    pad_config_format_action(cfg, PAD_ACT_DODGE, dodge_s, sizeof dodge_s);
    pad_config_format_action(cfg, PAD_ACT_INTERACT, interact_s, sizeof interact_s);
    pad_config_format_action(cfg, PAD_ACT_CROUCH, crouch_s, sizeof crouch_s);
    pad_config_format_action(cfg, PAD_ACT_SNEAK, sneak_s, sizeof sneak_s);
    pad_config_format_action(cfg, PAD_ACT_LOCK, lock_s, sizeof lock_s);
    pad_config_format_action(cfg, PAD_ACT_FUNC, func_s, sizeof func_s);
    pad_config_format_action(cfg, PAD_ACT_RUN, run_s, sizeof run_s);
    pad_config_format_action(cfg, PAD_ACT_AMMO_UP, au_s, sizeof au_s);
    pad_config_format_action(cfg, PAD_ACT_AMMO_DOWN, ad_s, sizeof ad_s);
    pad_config_format_action(cfg, PAD_ACT_ITEM_LEFT, il_s, sizeof il_s);
    pad_config_format_action(cfg, PAD_ACT_ITEM_RIGHT, ir_s, sizeof ir_s);
    pad_config_format_action(cfg, PAD_ACT_ART1, a1_s, sizeof a1_s);
    pad_config_format_action(cfg, PAD_ACT_ART2, a2_s, sizeof a2_s);
    pad_config_format_action(cfg, PAD_ACT_ART3, a3_s, sizeof a3_s);
    pad_config_format_action(cfg, PAD_ACT_CHAT, chat_s, sizeof chat_s);
    riseaim_log("[riseaim/pad] %s ver=%d en=%d pad_layout=%s eff=%s aim=%s shoot=%s sheathe=%s reload=%s dodge=%s interact=%s crouch=%s sneak=%s lock=%s func=%s run=%s\n",
                tag, cfg->ini_version, cfg->enabled,
                pad_layout_ini_name(cfg->layout_mode),
                pad_layout_ini_name(pad_effective_layout(cfg)),
                aim_s, shoot_s, sheathe_s, reload_s, dodge_s,
                interact_s, crouch_s, sneak_s, lock_s, func_s, run_s);
    riseaim_log("[riseaim/pad] %s ammo=%s/%s item=%s/%s arts=%s/%s/%s chat=%s\n",
                tag, au_s, ad_s, il_s, ir_s, a1_s, a2_s, a3_s, chat_s);
    riseaim_log("[riseaim/pad] %s sens cam=%.2f aim=%.2f crouch=%.2f\n",
                tag, (double)cfg->cam_sens, (double)cfg->aim_sens, (double)cfg->crouch_sens);
    if (cfg->layout_mode != PAD_LAYOUT_AUTO) {
        riseaim_log("[riseaim/pad] layout=%s src=manual\n",
                    pad_layout_ini_name(cfg->layout_mode));
    }
}

static int load_from_disk_locked(int is_reload) {
    char *txt = read_file_text(g_ini_path);
    int missing = (txt == NULL);
    if (missing && !is_reload && g_ini_path[0]) {
        pad_config_defaults(&g_cfg);
        sync_cfg_atomics_locked();
        int gen = write_full_default_ini_locked();
        riseaim_log("[riseaim/pad] generated default rise_aim.ini (ini_version=%d ok=%d)\n",
                    PAD_INI_VERSION, gen);
        log_active_summary(&g_cfg, "init");
        return 1;
    }

    PadConfig next;
    int ok = pad_config_parse_text(txt ? txt : "", &g_cfg, &next);
    free(txt);
    g_cfg = next;
    sync_cfg_atomics_locked();

    if (ok && g_cfg.migrated_from_legacy && g_ini_path[0]) {
        save_ini_locked(&g_cfg);
    } else {
        refresh_attr_locked();
    }

    if (!is_reload) {
        log_active_summary(&g_cfg, "init");
    } else if (ok) {
        log_active_summary(&g_cfg, "hot-reload");
    } else {
        riseaim_log("[riseaim/pad] hot-reload kept previous valid config due to conflict\n");
    }

    if (ok && g_gameopts.valid) {
        RiseOwnership own;
        pad_eval_ownership(&g_cfg, &g_gameopts, &own, 1);
    }
    return ok;
}

void pad_config_init_path(const char *ini_path) {
    AcquireSRWLockExclusive(&g_pad_lock);
    pad_config_defaults(&g_cfg);
    InterlockedExchange(&g_ini_deleted, 0);
    if (ini_path && ini_path[0]) {
        snprintf(g_ini_path, sizeof g_ini_path, "%s", ini_path);
    } else {
        g_ini_path[0] = '\0';
    }
    load_from_disk_locked(0);
    ReleaseSRWLockExclusive(&g_pad_lock);
}

void pad_config_init(const char *module_dir) {
    char path[MAX_PATH] = "";
    if (module_dir && module_dir[0]) {
        snprintf(path, sizeof path, "%s\\rise_aim.ini", module_dir);
    }
    pad_config_init_path(path);
}

const char *pad_config_ini_path(void) {
    return g_ini_path;
}

int pad_config_is_deleted(void) {
    return InterlockedCompareExchange(&g_ini_deleted, 0, 0) != 0;
}

int pad_config_poll_reload(void) {
    if (!g_ini_path[0] || pad_config_is_deleted()) return 0;
    WIN32_FILE_ATTRIBUTE_DATA attr;
    if (!GetFileAttributesExA(g_ini_path, GetFileExInfoStandard, &attr)) return 0;

    AcquireSRWLockShared(&g_pad_lock);
    int changed = !g_last_attr_valid ||
                  attr.ftLastWriteTime.dwLowDateTime != g_last_attr.ftLastWriteTime.dwLowDateTime ||
                  attr.ftLastWriteTime.dwHighDateTime != g_last_attr.ftLastWriteTime.dwHighDateTime ||
                  attr.nFileSizeLow != g_last_attr.nFileSizeLow;
    ReleaseSRWLockShared(&g_pad_lock);
    if (!changed) return 0;

    AcquireSRWLockExclusive(&g_pad_lock);
    changed = !g_last_attr_valid ||
              attr.ftLastWriteTime.dwLowDateTime != g_last_attr.ftLastWriteTime.dwLowDateTime ||
              attr.ftLastWriteTime.dwHighDateTime != g_last_attr.ftLastWriteTime.dwHighDateTime ||
              attr.nFileSizeLow != g_last_attr.nFileSizeLow;
    int reloaded = 0;
    if (changed) {
        load_from_disk_locked(1);
        reloaded = 1;
    }
    ReleaseSRWLockExclusive(&g_pad_lock);
    return reloaded;
}

int pad_config_reload_now(void) {
    AcquireSRWLockExclusive(&g_pad_lock);
    InterlockedExchange(&g_ini_deleted, 0);
    int ok = load_from_disk_locked(1);
    ReleaseSRWLockExclusive(&g_pad_lock);
    return ok;
}

void pad_config_get(PadConfig *out) {
    if (!out) return;
    AcquireSRWLockShared(&g_pad_lock);
    *out = g_cfg;
    ReleaseSRWLockShared(&g_pad_lock);
}

int pad_config_set_slot_combo(PadAction act, int slot, PadButton btn,
                              PadButton mod_btn, char *err_buf, size_t err_sz) {
    if (err_buf && err_sz) err_buf[0] = '\0';
    if (act < 0 || act >= PAD_ACT_COUNT || (slot != 0 && slot != 1) ||
        btn < PAD_BTN_NONE || btn >= PAD_BTN_PHYS_COUNT ||
        mod_btn < PAD_BTN_NONE || mod_btn >= PAD_BTN_COUNT) {
        return 0;
    }
    if (btn == PAD_BTN_NONE) mod_btn = PAD_BTN_NONE;
    if (mod_btn == btn) mod_btn = PAD_BTN_NONE;
    if (act == PAD_ACT_FUNC && mod_btn != PAD_BTN_NONE) {
        if (err_buf && err_sz) snprintf(err_buf, err_sz, "功能键必须为单个按键 / pad_func must be single button");
        return 0;
    }

    AcquireSRWLockExclusive(&g_pad_lock);
    PadConfig cand = g_cfg;
    cand.keys[act][slot] = btn;
    cand.combo[act][slot] = mod_btn;
    if (cand.keys[act][0] == PAD_BTN_NONE && cand.keys[act][1] != PAD_BTN_NONE) {
        cand.keys[act][0] = cand.keys[act][1];
        cand.combo[act][0] = cand.combo[act][1];
        cand.keys[act][1] = PAD_BTN_NONE;
        cand.combo[act][1] = PAD_BTN_NONE;
    }
    if (slot_pair_equal(cand.keys[act][0], cand.combo[act][0],
                        cand.keys[act][1], cand.combo[act][1])) {
        cand.keys[act][1] = PAD_BTN_NONE;
        cand.combo[act][1] = PAD_BTN_NONE;
    }

    PadAction ca = PAD_ACT_AIM, cb = PAD_ACT_AIM;
    PadButton cbtn = PAD_BTN_NONE, cmod = PAD_BTN_NONE;
    if (check_conflicts_ex(&cand, &ca, &cb, &cbtn, &cmod)) {
        PadAction other = (ca == act) ? cb : ca;
        PadLayout ceff = (cand.layout_mode != PAD_LAYOUT_AUTO) ? cand.layout_mode : g_pad_det.detected;
        if (ceff != PAD_LAYOUT_XBOX && ceff != PAD_LAYOUT_SWITCH && ceff != PAD_LAYOUT_PS4) {
            ceff = PAD_LAYOUT_XBOX;
        }
        char cdesc[48];
        if (cmod != PAD_BTN_NONE) {
            snprintf(cdesc, sizeof cdesc, "%s+%s", pad_button_label(cmod, ceff), pad_button_label(cbtn, ceff));
        } else {
            snprintf(cdesc, sizeof cdesc, "%s", pad_button_label(cbtn, ceff));
        }
        char msg[256];
        int art_on_func = (act >= PAD_ACT_ART1 && act <= PAD_ACT_ART3) &&
                          (mod_btn == PAD_BTN_FUNC || mod_btn == PAD_BTN_LB ||
                           (mod_btn != PAD_BTN_NONE &&
                            (mod_btn == g_cfg.keys[PAD_ACT_FUNC][0] ||
                             (g_cfg.keys[PAD_ACT_FUNC][1] != PAD_BTN_NONE && mod_btn == g_cfg.keys[PAD_ACT_FUNC][1]))));
        if (art_on_func) {
            snprintf(msg, sizeof msg,
                     "狩技绑定在功能键上，与快捷轮盘/切道具重叠，建议改用 %s+%s/%s/%s (CONFLICT: %s -> %s)",
                     pad_button_label(PAD_BTN_RB, ceff), pad_button_label(PAD_BTN_X, ceff),
                     pad_button_label(PAD_BTN_Y, ceff), pad_button_label(PAD_BTN_B, ceff),
                     cdesc, k_actions[other].ini_key);
        } else {
            snprintf(msg, sizeof msg, "CONFLICT: %s already bound to %s",
                     cdesc, k_actions[other].ini_key);
        }
        if (err_buf && err_sz) snprintf(err_buf, err_sz, "%s", msg);
        g_cfg.has_conflict = 1;
        g_cfg.status_is_err = 1;
        snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg, "%s", msg);
        ReleaseSRWLockExclusive(&g_pad_lock);
        riseaim_log("[riseaim/pad] CONFLICT ui key=%s for %s already bound to %s (rejected)\n",
                    cdesc, k_actions[act].ini_key, k_actions[other].ini_key);
        return 0;
    }

    char vdesc[48];
    PadLayout veff = (cand.layout_mode != PAD_LAYOUT_AUTO) ? cand.layout_mode : g_pad_det.detected;
    if (veff != PAD_LAYOUT_XBOX && veff != PAD_LAYOUT_SWITCH && veff != PAD_LAYOUT_PS4) {
        veff = PAD_LAYOUT_XBOX;
    }
    int fmt_slot = (slot == 1 && cand.keys[act][1] == PAD_BTN_NONE) ? 0 : slot;
    {
        PadButton fk = cand.keys[act][fmt_slot];
        PadButton fm = cand.combo[act][fmt_slot];
        if (fk == PAD_BTN_NONE) {
            snprintf(vdesc, sizeof vdesc, "None");
        } else if (fm != PAD_BTN_NONE && fm != fk) {
            snprintf(vdesc, sizeof vdesc, "%s+%s", pad_button_label(fm, veff), pad_button_label(fk, veff));
        } else {
            snprintf(vdesc, sizeof vdesc, "%s", pad_button_label(fk, veff));
        }
    }
    cand.ini_version = PAD_INI_VERSION;
    cand.has_conflict = 0;
    cand.has_error = 0;
    cand.status_is_err = 0;
    snprintf(cand.status_msg, sizeof cand.status_msg,
             "Saved: %s -> %s", k_actions[act].ini_key, vdesc);
    g_cfg = cand;
    sync_cfg_atomics_locked();
    int saved = save_ini_locked(&g_cfg);
    if (!saved && g_ini_path[0]) {
        snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg,
                 "Applied in memory (INI write failed)");
        g_cfg.status_is_err = 1;
    }
    RiseGameOpts opts_snap = g_gameopts;
    ReleaseSRWLockExclusive(&g_pad_lock);

    riseaim_log("[riseaim/pad] rebind %s slot=%d -> %s (saved=%d)\n",
                k_actions[act].ini_key, slot, vdesc, saved);
    if (opts_snap.valid) {
        RiseOwnership own;
        pad_eval_ownership(&cand, &opts_snap, &own, 1);
    }
    return 1;
}

int pad_config_set_slot(PadAction act, int slot, PadButton btn,
                        char *err_buf, size_t err_sz) {
    return pad_config_set_slot_combo(act, slot, btn, PAD_BTN_NONE, err_buf, err_sz);
}

int pad_config_set_menu_pos(int x, int y, char *err_buf, size_t err_sz) {
    if (err_buf && err_sz) err_buf[0] = '\0';
    if (pad_config_is_deleted()) return 0;
    AcquireSRWLockExclusive(&g_pad_lock);
    if (g_cfg.has_menu_pos && g_cfg.menu_pos_x == x && g_cfg.menu_pos_y == y) {
        ReleaseSRWLockExclusive(&g_pad_lock);
        return 1;
    }
    g_cfg.has_menu_pos = 1;
    g_cfg.menu_pos_x = x;
    g_cfg.menu_pos_y = y;
    sync_cfg_atomics_locked();
    int saved = save_ini_locked(&g_cfg);
    ReleaseSRWLockExclusive(&g_pad_lock);
    riseaim_log("[riseaim/padmenu] saved menu pos (%d, %d) saved=%d\n", x, y, saved);
    return saved;
}

int pad_config_set_sens(PadSensKind kind, float val, int flush_disk,
                        char *err_buf, size_t err_sz) {
    if (err_buf && err_sz) err_buf[0] = '\0';
    float clamped = pad_sens_clamp(val);
    const char *kname = (kind == PAD_SENS_AIM) ? "pad_aim_sens" :
                        (kind == PAD_SENS_CROUCH) ? "pad_crouch_sens" : "pad_cam_sens";

    AcquireSRWLockExclusive(&g_pad_lock);
    float *slot = (kind == PAD_SENS_AIM) ? &g_cfg.aim_sens :
                  (kind == PAD_SENS_CROUCH) ? &g_cfg.crouch_sens : &g_cfg.cam_sens;
    int changed = (fabsf(*slot - clamped) >= 0.004f);
    *slot = clamped;
    g_cfg.ini_version = PAD_INI_VERSION;
    sync_cfg_atomics_locked();
    int saved = 1;
    if (flush_disk && !pad_config_is_deleted()) {
        saved = save_ini_locked(&g_cfg);
    }
    if (changed) {
        snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg,
                 "灵敏度已更新: %s=%.2f", kname, (double)clamped);
        g_cfg.status_is_err = 0;
    }
    float cs = g_cfg.cam_sens, as = g_cfg.aim_sens, crs = g_cfg.crouch_sens;
    ReleaseSRWLockExclusive(&g_pad_lock);

    if (changed) {
        riseaim_log("[riseaim/pad] sens_set %s=%.2f (cam=%.2f aim=%.2f crouch=%.2f saved=%d)\n",
                    kname, (double)clamped, (double)cs, (double)as, (double)crs,
                    flush_disk ? saved : 0);
    }
    return 1;
}

int pad_config_set_layout(PadLayout mode, char *err_buf, size_t err_sz) {
    if (err_buf && err_sz) err_buf[0] = '\0';
    if (mode != PAD_LAYOUT_AUTO && mode != PAD_LAYOUT_XBOX &&
        mode != PAD_LAYOUT_SWITCH && mode != PAD_LAYOUT_PS4) {
        if (err_buf && err_sz) snprintf(err_buf, err_sz, "Invalid pad_layout");
        return 0;
    }

    AcquireSRWLockExclusive(&g_pad_lock);
    g_cfg.layout_mode = mode;
    sync_cfg_atomics_locked();
    g_cfg.ini_version = PAD_INI_VERSION;
    PadLayout det = g_pad_det.detected;
    if (det != PAD_LAYOUT_XBOX && det != PAD_LAYOUT_SWITCH && det != PAD_LAYOUT_PS4) {
        det = PAD_LAYOUT_XBOX;
    }
    PadLayout eff = (mode != PAD_LAYOUT_AUTO) ? mode : det;
    int saved = 1;
    if (!pad_config_is_deleted()) {
        saved = save_ini_locked(&g_cfg);
    }
    if (mode == PAD_LAYOUT_AUTO) {
        snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg,
                 "手柄布局已切换为自动 (当前生效: %s，键位绑定不变)",
                 pad_layout_ui_title(eff));
    } else {
        snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg,
                 "手柄布局已手动切换为 %s (键位绑定不变)",
                 pad_layout_ui_title(eff));
    }
    g_cfg.status_is_err = 0;
    ReleaseSRWLockExclusive(&g_pad_lock);

    if (mode != PAD_LAYOUT_AUTO) {
        riseaim_log("[riseaim/pad] layout=%s src=manual (saved=%d)\n",
                    pad_layout_ini_name(mode), saved);
    } else {
        riseaim_log("[riseaim/pad] layout=%s src=auto (detected=%s saved=%d)\n",
                    pad_layout_ini_name(eff), pad_layout_ini_name(det), saved);
    }
    return 1;
}

int pad_config_flush_ini(void) {
    if (pad_config_is_deleted()) return 0;
    AcquireSRWLockExclusive(&g_pad_lock);
    int saved = save_ini_locked(&g_cfg);
    ReleaseSRWLockExclusive(&g_pad_lock);
    return saved;
}

int pad_config_reset_defaults(char *err_buf, size_t err_sz) {
    if (err_buf && err_sz) err_buf[0] = '\0';
    AcquireSRWLockExclusive(&g_pad_lock);
    pad_config_defaults(&g_cfg);
    sync_cfg_atomics_locked();
    int saved = write_full_default_ini_locked();
    snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg,
             saved ? "已恢复崛起默认键位 (rise_aim.ini 已重置)" : "已恢复崛起默认键位 (内存生效)");
    g_cfg.status_is_err = 0;
    ReleaseSRWLockExclusive(&g_pad_lock);
    riseaim_log("[riseaim/pad] reset to Rise defaults (ini_version=%d) saved=%d\n",
                PAD_INI_VERSION, saved);
    return 1;
}

int pad_config_delete_local_ini(char *err_buf, size_t err_sz) {
    if (err_buf && err_sz) err_buf[0] = '\0';
    AcquireSRWLockExclusive(&g_pad_lock);
    int deleted = 0;
    if (g_ini_path[0]) {
        if (DeleteFileA(g_ini_path)) {
            deleted = 1;
        } else if (GetLastError() == ERROR_FILE_NOT_FOUND) {
            deleted = 1;
        }
    }
    InterlockedExchange(&g_ini_deleted, 1);
    g_last_attr_valid = 0;
    pad_config_defaults(&g_cfg);
    sync_cfg_atomics_locked();
    snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg,
             deleted ? "已清除本地 rise_aim.ini，重启游戏将自动重新生成默认配置"
                     : "清除本地配置失败 (文件可能被占用)");
    g_cfg.status_is_err = deleted ? 0 : 1;
    if (!deleted && err_buf && err_sz) {
        snprintf(err_buf, err_sz, "DeleteFile failed (%lu)", (unsigned long)GetLastError());
    }
    ReleaseSRWLockExclusive(&g_pad_lock);
    riseaim_log("[riseaim/pad] deleted local rise_aim.ini ok=%d (restart game to regenerate defaults)\n",
                deleted);
    return deleted;
}

int pad_config_export_diagnostics(char *out_path, size_t out_sz) {
    char diag_path[MAX_PATH] = "riseaim_diag.txt";
    AcquireSRWLockShared(&g_pad_lock);
    PadConfig cfg_snap = g_cfg;
    RiseGameOpts opts_snap = g_gameopts;
    RiseGateDiag gate_snap = g_gate_diag;
    RiseArtStatus art_snap = g_art_status;
    RiseSensLive sens_snap;
    pad_diag_get_sens_live(&sens_snap);
    RisePadDetectInfo det_snap = g_pad_det;
    int ini_del = pad_config_is_deleted();
    if (g_ini_path[0]) {
        snprintf(diag_path, sizeof diag_path, "%s", g_ini_path);
        char *slash = strrchr(diag_path, '\\');
        char *fslash = strrchr(diag_path, '/');
        if (fslash && (!slash || fslash > slash)) slash = fslash;
        if (slash) {
            snprintf(slash + 1, sizeof diag_path - (size_t)(slash + 1 - diag_path), "riseaim_diag.txt");
        } else {
            snprintf(diag_path, sizeof diag_path, "riseaim_diag.txt");
        }
    }
    char *raw_ini = g_ini_path[0] ? read_file_text(g_ini_path) : NULL;
    ReleaseSRWLockShared(&g_pad_lock);

    RiseOwnership own;
    pad_eval_ownership(&cfg_snap, &opts_snap, &own, 0);

    FILE *f = fopen(diag_path, "wb");
    if (!f) {
        free(raw_ini);
        return 0;
    }

    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(f, "=== Rise Aim (崛起重弩手感 Mod) Diagnostics ===\n");
    fprintf(f, "version: " RISEAIM_VERSION "\n");
    fprintf(f, "timestamp: %04u-%02u-%02u %02u:%02u:%02u\n",
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    fprintf(f, "port_version: %s (known=%d accepted=%d)\n",
            sym_effective_port(), (int)sym_port_is_known(), (int)sym_port_accepted());
    fprintf(f, "ini_path: %s (deleted_pending_restart=%d)\n\n",
            g_ini_path[0] ? g_ini_path : "(none)", ini_del);

    {
        PadLayout eff_d = (cfg_snap.layout_mode != PAD_LAYOUT_AUTO) ? cfg_snap.layout_mode : det_snap.detected;
        if (eff_d != PAD_LAYOUT_XBOX && eff_d != PAD_LAYOUT_SWITCH && eff_d != PAD_LAYOUT_PS4) {
            eff_d = PAD_LAYOUT_XBOX;
        }
        fprintf(f, "[Gamepad Controller & Layout]\n");
        fprintf(f, "pad_layout=%s effective_layout=%s src=%s sdl_ok=%d connected=%d\n",
                pad_layout_ini_name(cfg_snap.layout_mode),
                pad_layout_ini_name(eff_d),
                cfg_snap.layout_mode != PAD_LAYOUT_AUTO ? "manual" : det_snap.src,
                det_snap.sdl_ok, det_snap.connected);
        fprintf(f, "detected_type=%s name=\"%s\" vid=%04X pid=%04X menu_keys=%s\n\n",
                det_snap.type_tag, det_snap.name,
                (unsigned)det_snap.vid, (unsigned)det_snap.pid,
                pad_layout_menu_pair_label(eff_d));
    }

    fprintf(f, "[GameOptions Page 3 (Read-Only)]\n");
    fprintf(f, "valid=%d\n", opts_snap.valid);
    fprintf(f, "%s\n\n", own.gameopt_log);

    fprintf(f, "[Ownership & Overrides]\n");
    fprintf(f, "%s\n", own.taken_ui);
    fprintf(f, "%s\n", own.native_kept_ui);
    fprintf(f, "taken=%d native_kept=%s override_count=%d internal_conflict=%d\n",
            own.taken_count, own.native_kept_log, own.override_count, cfg_snap.has_conflict);
    for (int a = 0; a < PAD_ACT_COUNT; a++) {
        if (own.action_override[a]) {
            char bdesc[64];
            pad_config_format_action(&cfg_snap, (PadAction)a, bdesc, sizeof bdesc);
            fprintf(f, "  override: %s=%s -> %s\n",
                    k_actions[a].ini_key, bdesc, own.action_note[a]);
        }
    }
    if (own.art_on_func_warn) {
        fprintf(f, "  warn: %s\n", own.art_func_warn_ui);
    }
    if (cfg_snap.status_msg[0]) {
        fprintf(f, "status_msg: %s\n", cfg_snap.status_msg);
    }

    fprintf(f, "\n[Gamepad Sensitivity]\n");
    {
        const char *mname = (sens_snap.mode == 2) ? "CROUCH" :
                            (sens_snap.mode == 1) ? "AIM" : "CAM";
        fprintf(f, "pad_cam_sens=%.2f pad_aim_sens=%.2f pad_crouch_sens=%.2f active=%s(%.2f)\n",
                (double)cfg_snap.cam_sens, (double)cfg_snap.aim_sens,
                (double)cfg_snap.crouch_sens, mname, (double)sens_snap.value);
        fprintf(f, "pad_func_tap_ms=%d (%s)\n",
                cfg_snap.func_tap_ms,
                cfg_snap.func_tap_ms > 0 ? "native_L_on_tap" : "disabled");
    }

    fprintf(f, "\n[Hunter Art Delivery & Equipped Status]\n");
    fprintf(f, "art_delivery=%s port_art_keys=%d valid=%d any_equipped=%d\n",
            art_snap.delivery[0] ? art_snap.delivery : "native",
            art_snap.port_art_keys, art_snap.valid, art_snap.any_equipped);
    for (int k = 0; k < 3; k++) {
        fprintf(f, "  art%d: id=%u gauge=%d/%d\n",
                k + 1, (unsigned)art_snap.art_id[k],
                (int)art_snap.cur_gauge[k], (int)art_snap.max_gauge[k]);
    }
    if (art_snap.valid && !art_snap.any_equipped) {
        fprintf(f, "  notice: 未检测到已装备的狩技（新角色默认未装备狩技）\n");
    }

    fprintf(f, "\n[Gate & Input Suppression]\n");
    fprintf(f, "valid=%d ctx=%s weapon=%d taken=%d ui=%d suppress=%d fg=%d overlay=%d port=%d nvars=%d detail=%s\n",
            gate_snap.valid, gate_snap.ctx[0] ? gate_snap.ctx : "?",
            gate_snap.weapon, gate_snap.taken, gate_snap.ui, gate_snap.suppress,
            gate_snap.fg, gate_snap.overlay, gate_snap.port, gate_snap.nvars,
            gate_snap.detail[0] ? gate_snap.detail : "none");
    fprintf(f, "suppress_transitions=%u overlay_suppress_transitions=%u siege_sel_blocks=%u\n",
            (unsigned)gate_snap.suppress_transitions,
            (unsigned)gate_snap.overlay_suppress_transitions,
            (unsigned)gate_snap.siege_sel_blocks);
    fprintf(f, "last_gate_reason=%s\n",
            gate_snap.last_gate_reason[0] ? gate_snap.last_gate_reason : "(none)");
    fprintf(f, "note: host->suppress=1 occurs when Recomp Settings (F1 / Plus+Minus), Forge menu (Insert), or text input is open; closing the overlay restores taken=14 immediately.\n");

    fprintf(f, "\n[Resolved Guest Symbols (sig=%u/%u table=%u/%u fail=%u)]\n",
            (unsigned)g_riseaim_syms.sig_count, (unsigned)SYM_G_COUNT,
            (unsigned)g_riseaim_syms.table_count, (unsigned)SYM_G_COUNT,
            (unsigned)g_riseaim_syms.fail_count);
    static const char *const k_sym_names[SYM_G_COUNT] = {
        "HBG_RETICLE_MODE", "HBG_MUZZLE_POS", "HBG_AIM_ACT", "CAMERA_STICK",
        "AIM_CAMERA", "STICK_HEADING", "AIM_TURN", "SET_ACTION", "SET_ACTION_VT",
        "ROOT_MOTION", "ANIM_MOTION", "BODY_TURN", "FN_AMMO_BAR", "FN_AMMO_SYNC",
        "FN_AMMO_ADD", "FN_PLAYER_INIT", "FN_PL_NO_INPUT", "FN_REQ_CLEAR",
        "FN_ART_HOOK", "FN_ART_READY",
        "game_ctx", "players", "options", "quest"
    };
    const uint32_t sym_vals[SYM_G_COUNT] = {
        g_riseaim_syms.hbg_reticle_mode, g_riseaim_syms.hbg_muzzle_pos,
        g_riseaim_syms.hbg_aim_act, g_riseaim_syms.camera_stick,
        g_riseaim_syms.aim_camera, g_riseaim_syms.stick_heading,
        g_riseaim_syms.aim_turn, g_riseaim_syms.set_action,
        g_riseaim_syms.set_action_vt, g_riseaim_syms.root_motion,
        g_riseaim_syms.anim_motion, g_riseaim_syms.body_turn,
        g_riseaim_syms.fn_ammo_bar, g_riseaim_syms.fn_ammo_sync,
        g_riseaim_syms.fn_ammo_add, g_riseaim_syms.fn_player_init,
        g_riseaim_syms.fn_pl_no_input, g_riseaim_syms.fn_req_clear,
        g_riseaim_syms.fn_art_hook, g_riseaim_syms.fn_art_ready,
        g_riseaim_syms.game_ctx, g_riseaim_syms.players,
        g_riseaim_syms.options, g_riseaim_syms.quest
    };
    for (int i = 0; i < SYM_G_COUNT; i++) {
        const char *src = g_riseaim_syms.meta[i].src == SYM_SRC_SIG ? "sig" :
                          g_riseaim_syms.meta[i].src == SYM_SRC_TABLE ? "table" : "default";
        fprintf(f, "  %-16s = 0x%08x (src=%s scans=%u cands=%u)\n",
                k_sym_names[i], sym_vals[i], src,
                (unsigned)g_riseaim_syms.meta[i].scans,
                (unsigned)g_riseaim_syms.meta[i].candidates);
    }
    extern int aim_strafe_is_active(void);
    extern void aim_strafe_write_diag(FILE *f);
    fprintf(f, "\n[Aimed movement]\n");
    fprintf(f, "guest_state=%d aim_strafe_active=%d camera_counters=%d\n",
            sym_guest_state(), aim_strafe_is_active(),
            g_riseaim_mousecam.stick_runs && g_riseaim_mousecam.aimcam_runs);
    aim_strafe_write_diag(f);
    fprintf(f, "\n[Mousecam Host Bind]\n");
    fprintf(f, "bound=%d src=%s dx=%p cam=%p take_turn=%p aim_pitch_turn=%p\n\n",
            (int)g_riseaim_mousecam.bound,
            g_riseaim_mousecam.src ? g_riseaim_mousecam.src : "none",
            (const void *)g_riseaim_mousecam.raw_x,
            (const void *)g_riseaim_mousecam.cam_ptr,
            (const void *)g_riseaim_mousecam.take_turn,
            (const void *)g_riseaim_mousecam.aim_pitch_turn);

    char sec[2048];
    pad_config_format_section(&cfg_snap, sec, sizeof sec);
    fprintf(f, "[Active Memory Gamepad Section]\n%s\n", sec);

    fprintf(f, "[Disk rise_aim.ini Raw]\n");
    if (raw_ini) {
        fprintf(f, "%s\n", raw_ini);
        free(raw_ini);
    } else {
        fprintf(f, "(file not present on disk)\n");
    }

    long sz = ftell(f);
    fclose(f);
    if (out_path && out_sz) snprintf(out_path, out_sz, "%s", diag_path);
    riseaim_log("[riseaim/diag] exported %s (%ld bytes)\n", diag_path, sz > 0 ? sz : 0L);
    return 1;
}
