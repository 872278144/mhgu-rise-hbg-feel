#include "keymap.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

extern void riseaim_log(const char *fmt, ...);

typedef struct ActionMeta {
    const char *ini_name;
    const char *default_token;
} ActionMeta;

static const ActionMeta k_actions[KM_COUNT] = {
    [KM_ATTACK_X] = {"AttackX", "mouse:left"},
    [KM_ATTACK_A] = {"AttackA", "mouse:right"},
    [KM_CHORD_XA] = {"ChordXA", ""},
    [KM_WEAPON_R] = {"WeaponR", "key:E"},
    [KM_ITEM_USE] = {"ItemUse", "key:R"},
    [KM_INTERACT] = {"Interact", "mouse:right"},
    [KM_DASH]     = {"Dash", "key:E"},
    [KM_DODGE]    = {"Dodge", "key:Space"},
    [KM_CROUCH]   = {"Crouch", "key:Space"},
    [KM_FIELD_L]  = {"FieldL", "key:Q"},
    [KM_FIELD_ZL] = {"FieldZL", "key:Tab"},
    [KM_FIELD_ZR] = {"FieldZR", "key:T"},
};

typedef struct NamedVk {
    const char *norm;
    int vk;
} NamedVk;

static const NamedVk k_mouse_vks[] = {
    {"left", VK_LBUTTON},
    {"right", VK_RBUTTON},
    {"middle", VK_MBUTTON},
    {"x1", VK_XBUTTON1},
    {"x2", VK_XBUTTON2},
};

static const NamedVk k_key_vks[] = {
    {"space", VK_SPACE},
    {"leftshift", VK_LSHIFT},
    {"lshift", VK_LSHIFT},
    {"shift", VK_SHIFT},
    {"rightshift", VK_RSHIFT},
    {"rshift", VK_RSHIFT},
    {"leftctrl", VK_LCONTROL},
    {"lctrl", VK_LCONTROL},
    {"leftcontrol", VK_LCONTROL},
    {"ctrl", VK_CONTROL},
    {"rightctrl", VK_RCONTROL},
    {"rctrl", VK_RCONTROL},
    {"rightcontrol", VK_RCONTROL},
    {"leftalt", VK_LMENU},
    {"lalt", VK_LMENU},
    {"alt", VK_MENU},
    {"rightalt", VK_RMENU},
    {"ralt", VK_RMENU},
    {"tab", VK_TAB},
    {"return", VK_RETURN},
    {"enter", VK_RETURN},
    {"kpenter", VK_RETURN},
    {"keypadenter", VK_RETURN},
    {"backspace", VK_BACK},
    {"escape", VK_ESCAPE},
    {"esc", VK_ESCAPE},
    {"up", VK_UP},
    {"down", VK_DOWN},
    {"left", VK_LEFT},
    {"right", VK_RIGHT},
    {"capslock", VK_CAPITAL},
    {"insert", VK_INSERT},
    {"delete", VK_DELETE},
    {"home", VK_HOME},
    {"end", VK_END},
    {"pageup", VK_PRIOR},
    {"pagedown", VK_NEXT},
};

static volatile LONG g_vk[KM_COUNT];
static volatile LONG g_sdl_track_active;
static volatile LONG g_sdl_tracked_mask;
static volatile LONG g_sdl_down_mask;
static volatile LONG g_sdl_ctrl_mask;
static volatile LONG g_sdl_dual_bits; /* L/R shift, L/R ctrl, L/R alt, ret/kp_ret */
static char g_labels[KM_COUNT][32];
static SRWLOCK g_label_lock = SRWLOCK_INIT;
static char g_ini_path[MAX_PATH];
static WIN32_FILE_ATTRIBUTE_DATA g_last_attr;
static int g_last_attr_valid;
static int g_ctrl_vks[2];

enum {
    DUAL_LSHIFT = 1 << 0,
    DUAL_RSHIFT = 1 << 1,
    DUAL_LCTRL  = 1 << 2,
    DUAL_RCTRL  = 1 << 3,
    DUAL_LALT   = 1 << 4,
    DUAL_RALT   = 1 << 5,
    DUAL_RETURN = 1 << 6,
    DUAL_KPRET  = 1 << 7,
};

static int vk_matches_sdl_mouse_btn(int vk, uint8_t btn) {
    switch (btn) {
    case 1: return vk == VK_LBUTTON;
    case 2: return vk == VK_MBUTTON;
    case 3: return vk == VK_RBUTTON;
    case 4: return vk == VK_XBUTTON1;
    case 5: return vk == VK_XBUTTON2;
    default: return 0;
    }
}

static int vk_matches_sdl_sc(int vk, uint32_t sc) {
    if (!vk || !sc) return 0;
    if (vk >= 0x41 && vk <= 0x5A) return sc == (uint32_t)(4 + (vk - 0x41));
    if (vk >= 0x31 && vk <= 0x39) return sc == (uint32_t)(30 + (vk - 0x31));
    if (vk == 0x30) return sc == 39u;
    if (vk >= VK_F1 && vk <= VK_F12) return sc == (uint32_t)(58 + (vk - VK_F1));
    switch (vk) {
    case VK_SPACE:    return sc == 44u;
    case VK_RETURN:   return sc == 40u || sc == 88u;
    case VK_TAB:      return sc == 43u;
    case VK_BACK:     return sc == 42u;
    case VK_ESCAPE:   return sc == 41u;
    case VK_CAPITAL:  return sc == 57u;
    case VK_INSERT:   return sc == 73u;
    case VK_HOME:     return sc == 74u;
    case VK_PRIOR:    return sc == 75u;
    case VK_DELETE:   return sc == 76u;
    case VK_END:      return sc == 77u;
    case VK_NEXT:     return sc == 78u;
    case VK_LSHIFT:   return sc == 225u;
    case VK_RSHIFT:   return sc == 229u;
    case VK_SHIFT:    return sc == 225u || sc == 229u;
    case VK_LCONTROL: return sc == 224u;
    case VK_RCONTROL: return sc == 228u;
    case VK_CONTROL:  return sc == 224u || sc == 228u;
    case VK_LMENU:    return sc == 226u;
    case VK_RMENU:    return sc == 230u;
    case VK_MENU:     return sc == 226u || sc == 230u;
    case VK_UP:       return sc == 82u;
    case VK_DOWN:     return sc == 81u;
    case VK_LEFT:     return sc == 80u;
    case VK_RIGHT:    return sc == 79u;
    default:          return 0;
    }
}

static int vk_is_sdl_trackable(int vk) {
    if (!vk) return 0;
    if (vk >= 0x41 && vk <= 0x5A) return 1;
    if (vk >= 0x30 && vk <= 0x39) return 1;
    if (vk >= VK_F1 && vk <= VK_F12) return 1;
    switch (vk) {
    case VK_LBUTTON: case VK_RBUTTON: case VK_MBUTTON:
    case VK_XBUTTON1: case VK_XBUTTON2:
    case VK_SPACE: case VK_RETURN: case VK_TAB: case VK_BACK: case VK_ESCAPE:
    case VK_CAPITAL: case VK_INSERT: case VK_HOME: case VK_PRIOR:
    case VK_DELETE: case VK_END: case VK_NEXT:
    case VK_LSHIFT: case VK_RSHIFT: case VK_SHIFT:
    case VK_LCONTROL: case VK_RCONTROL: case VK_CONTROL:
    case VK_LMENU: case VK_RMENU: case VK_MENU:
    case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT:
        return 1;
    default:
        return 0;
    }
}

static void sync_sdl_shadow_from_win32(void) {
    LONG tracked = 0;
    LONG down = 0;
    for (int i = 0; i < KM_COUNT; i++) {
        int vk = (int)InterlockedCompareExchange(&g_vk[i], 0, 0);
        if (vk_is_sdl_trackable(vk)) {
            tracked |= (1L << i);
            if ((GetAsyncKeyState(vk) & 0x8000) != 0) down |= (1L << i);
        }
    }
    LONG dual = 0;
    if (GetAsyncKeyState(VK_LSHIFT) & 0x8000)   dual |= DUAL_LSHIFT;
    if (GetAsyncKeyState(VK_RSHIFT) & 0x8000)   dual |= DUAL_RSHIFT;
    if (GetAsyncKeyState(VK_LCONTROL) & 0x8000) dual |= DUAL_LCTRL;
    if (GetAsyncKeyState(VK_RCONTROL) & 0x8000) dual |= DUAL_RCTRL;
    if (GetAsyncKeyState(VK_LMENU) & 0x8000)    dual |= DUAL_LALT;
    if (GetAsyncKeyState(VK_RMENU) & 0x8000)    dual |= DUAL_RALT;
    if (GetAsyncKeyState(VK_RETURN) & 0x8000)   dual |= DUAL_RETURN;
    LONG ctrl = 0;
    if (dual & DUAL_LCTRL) ctrl |= 1L;
    if (dual & DUAL_RCTRL) ctrl |= 2L;
    InterlockedExchange(&g_sdl_dual_bits, dual);
    InterlockedExchange(&g_sdl_ctrl_mask, ctrl);
    InterlockedExchange(&g_sdl_down_mask, down);
    InterlockedExchange(&g_sdl_tracked_mask, tracked);
}

static void normalize_name(const char *src, char *dst, size_t dst_size) {
    size_t n = 0;
    for (; *src && n + 1 < dst_size; src++) {
        unsigned char c = (unsigned char)*src;
        if (!isspace(c) && c != '_' && c != '-') {
            dst[n++] = (char)tolower(c);
        }
    }
    dst[n] = '\0';
}

static char *trim_inplace(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    return s;
}

static int parse_key_name(const char *val) {
    char norm[64];
    normalize_name(val, norm, sizeof norm);
    if (!norm[0]) return 0;

    if (norm[0] != '\0' && norm[1] == '\0') {
        unsigned char ch = (unsigned char)norm[0];
        if (isalpha(ch)) return (int)toupper(ch);
        if (isdigit(ch)) return (int)ch;
    }

    if ((norm[0] == 'f' || norm[0] == 'F') && isdigit((unsigned char)norm[1])) {
        int fn = atoi(norm + 1);
        if (fn >= 1 && fn <= 12) return VK_F1 + (fn - 1);
    }

    for (size_t i = 0; i < sizeof k_key_vks / sizeof k_key_vks[0]; i++) {
        if (strcmp(norm, k_key_vks[i].norm) == 0) return k_key_vks[i].vk;
    }
    return 0;
}

static int parse_binding_token(const char *raw, int *out_vk, char *out_label, size_t label_sz) {
    char buf[128];
    snprintf(buf, sizeof buf, "%s", raw ? raw : "");

    char *alt = strchr(buf, '|');
    if (alt) *alt = '\0';
    char *tok = trim_inplace(buf);
    if (!tok[0] || _stricmp(tok, "None") == 0) {
        if (out_vk) *out_vk = 0;
        if (out_label && label_sz) snprintf(out_label, label_sz, "none");
        return 0;
    }

    char *colon = strchr(tok, ':');
    if (!colon) return 0;
    *colon = '\0';
    char *kind = trim_inplace(tok);
    char *val = trim_inplace(colon + 1);
    if (!val[0]) return 0;

    if (_stricmp(kind, "mouse") == 0) {
        char norm[64];
        normalize_name(val, norm, sizeof norm);
        for (size_t i = 0; i < sizeof k_mouse_vks / sizeof k_mouse_vks[0]; i++) {
            if (strcmp(norm, k_mouse_vks[i].norm) == 0) {
                if (out_vk) *out_vk = k_mouse_vks[i].vk;
                if (out_label && label_sz) snprintf(out_label, label_sz, "mouse:%s", norm);
                return 1;
            }
        }
        return 0;
    }

    if (_stricmp(kind, "key") == 0) {
        int vk = parse_key_name(val);
        if (!vk) return 0;
        if (out_vk) *out_vk = vk;
        if (out_label && label_sz) snprintf(out_label, label_sz, "%s", val);
        return 1;
    }

    return 0;
}

static int find_action(const char *key) {
    char norm[64];
    normalize_name(key, norm, sizeof norm);
    for (int i = 0; i < KM_COUNT; i++) {
        char anorm[64];
        normalize_name(k_actions[i].ini_name, anorm, sizeof anorm);
        if (strcmp(norm, anorm) == 0) return i;
    }
    return -1;
}

static void apply_defaults(int vks[KM_COUNT], char labels[KM_COUNT][32]) {
    for (int i = 0; i < KM_COUNT; i++) {
        vks[i] = 0;
        snprintf(labels[i], 32, "none");
        if (k_actions[i].default_token[0]) {
            parse_binding_token(k_actions[i].default_token, &vks[i], labels[i], 32);
        }
    }
}

static void commit_state(const int vks[KM_COUNT], const char labels[KM_COUNT][32]) {
    AcquireSRWLockExclusive(&g_label_lock);
    for (int i = 0; i < KM_COUNT; i++) {
        InterlockedExchange(&g_vk[i], (LONG)vks[i]);
        snprintf(g_labels[i], sizeof g_labels[i], "%s", labels[i]);
    }
    ReleaseSRWLockExclusive(&g_label_lock);
    sync_sdl_shadow_from_win32();
}

static void log_keymap_summary(const char labels[KM_COUNT][32]) {
    riseaim_log(
        "[riseaim/keymap] AttackX=%s AttackA=%s ChordXA=%s WeaponR=%s ItemUse=%s Interact=%s Dash=%s Dodge=%s\n",
        labels[KM_ATTACK_X], labels[KM_ATTACK_A], labels[KM_CHORD_XA],
        labels[KM_WEAPON_R], labels[KM_ITEM_USE], labels[KM_INTERACT], labels[KM_DASH], labels[KM_DODGE]);
}

static void load_ini_now(void) {
    int vks[KM_COUNT];
    char labels[KM_COUNT][32];
    int base_vks[KM_COUNT];
    char base_labels[KM_COUNT][32];
    int hbg_vks[KM_COUNT];
    char hbg_labels[KM_COUNT][32];
    int base_set[KM_COUNT] = {0};
    int hbg_set[KM_COUNT] = {0};
    int hbg_count = 0;

    apply_defaults(vks, labels);
    memset(base_vks, 0, sizeof base_vks);
    memset(hbg_vks, 0, sizeof hbg_vks);

    FILE *f = g_ini_path[0] ? fopen(g_ini_path, "rb") : NULL;
    if (!f) {
        commit_state(vks, labels);
        riseaim_log("[riseaim/keymap] keymap: ini missing, defaults\n");
        log_keymap_summary(labels);
        return;
    }

    char line[512];
    int sec = 0; /* 0=other, 1=Actions.Kbm, 2=Actions.Kbm.Weapon.HBG */
    int first = 1;
    while (fgets(line, sizeof line, f)) {
        char *s = line;
        if (first) {
            first = 0;
            if ((unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) {
                s += 3;
            }
        }
        char *sc = strchr(s, ';');
        if (sc) *sc = '\0';
        char *hc = strchr(s, '#');
        if (hc) *hc = '\0';
        s = trim_inplace(s);
        if (!s[0]) continue;

        if (s[0] == '[') {
            char *rb = strchr(s, ']');
            if (rb) *rb = '\0';
            char *sec_name = trim_inplace(s + 1);
            if (_stricmp(sec_name, "Actions.Kbm") == 0) sec = 1;
            else if (_stricmp(sec_name, "Actions.Kbm.Weapon.HBG") == 0) sec = 2;
            else sec = 0;
            continue;
        }
        if (sec == 0) continue;

        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = trim_inplace(s);
        char *v = trim_inplace(eq + 1);
        int id = find_action(k);
        if (id < 0) continue;

        int parsed_vk = 0;
        char parsed_label[32] = "";
        if (parse_binding_token(v, &parsed_vk, parsed_label, sizeof parsed_label)) {
            if (sec == 1) {
                base_vks[id] = parsed_vk;
                snprintf(base_labels[id], sizeof base_labels[id], "%s", parsed_label);
                base_set[id] = 1;
            } else if (sec == 2) {
                hbg_vks[id] = parsed_vk;
                snprintf(hbg_labels[id], sizeof hbg_labels[id], "%s", parsed_label);
                hbg_set[id] = 1;
                hbg_count++;
            }
        }
    }
    fclose(f);

    if (hbg_count == 0) {
        commit_state(vks, labels);
        riseaim_log("[riseaim/keymap] keymap: ini missing, defaults\n");
        log_keymap_summary(labels);
        return;
    }

    for (int i = 0; i < KM_COUNT; i++) {
        if (hbg_set[i]) {
            vks[i] = hbg_vks[i];
            snprintf(labels[i], sizeof labels[i], "%s", hbg_labels[i]);
        } else if (base_set[i]) {
            vks[i] = base_vks[i];
            snprintf(labels[i], sizeof labels[i], "%s", base_labels[i]);
        }
    }

    commit_state(vks, labels);
    log_keymap_summary(labels);
}

static void resolve_ini_path(const char *module_dir) {
    char env[MAX_PATH];
    DWORD len = GetEnvironmentVariableA("MHGU_INI", env, sizeof env);
    if (len > 0 && len < sizeof env) {
        snprintf(g_ini_path, sizeof g_ini_path, "%s", env);
        return;
    }
    len = GetEnvironmentVariableA("MHGU_CONFIG", env, sizeof env);
    if (len > 0 && len < sizeof env) {
        snprintf(g_ini_path, sizeof g_ini_path, "%s", env);
        return;
    }

    char exe[MAX_PATH];
    if (GetModuleFileNameA(NULL, exe, sizeof exe) > 0) {
        char *slash = strrchr(exe, '\\');
        if (!slash) slash = strrchr(exe, '/');
        if (slash) {
            *slash = '\0';
            snprintf(g_ini_path, sizeof g_ini_path, "%s\\mhgurecomp.ini", exe);
            return;
        }
    }

    if (module_dir && module_dir[0]) {
        char tmp[MAX_PATH];
        snprintf(tmp, sizeof tmp, "%s", module_dir);
        for (int up = 0; up < 2; up++) {
            char *s = strrchr(tmp, '\\');
            char *f = strrchr(tmp, '/');
            if (f && (!s || f > s)) s = f;
            if (s) *s = '\0';
        }
        snprintf(g_ini_path, sizeof g_ini_path, "%s\\mhgurecomp.ini", tmp);
    }
}

void keymap_init(const char *module_dir) {
    g_ctrl_vks[0] = parse_key_name("Left Ctrl");
    g_ctrl_vks[1] = parse_key_name("Right Ctrl");

    resolve_ini_path(module_dir);
    g_last_attr_valid = GetFileAttributesExA(g_ini_path, GetFileExInfoStandard, &g_last_attr) ? 1 : 0;
    load_ini_now();
}

int keymap_poll_reload(void) {
    WIN32_FILE_ATTRIBUTE_DATA attr;
    int valid = GetFileAttributesExA(g_ini_path, GetFileExInfoStandard, &attr) ? 1 : 0;
    if (valid != g_last_attr_valid) {
        g_last_attr_valid = valid;
        if (valid) g_last_attr = attr;
        load_ini_now();
        return 1;
    }
    if (valid &&
        (attr.ftLastWriteTime.dwLowDateTime != g_last_attr.ftLastWriteTime.dwLowDateTime ||
         attr.ftLastWriteTime.dwHighDateTime != g_last_attr.ftLastWriteTime.dwHighDateTime ||
         attr.nFileSizeLow != g_last_attr.nFileSizeLow ||
         attr.nFileSizeHigh != g_last_attr.nFileSizeHigh)) {
        g_last_attr = attr;
        load_ini_now();
        return 1;
    }
    return 0;
}

int keymap_vk(KeymapAction act) {
    if (act < 0 || act >= KM_COUNT) return 0;
    return (int)InterlockedCompareExchange(&g_vk[act], 0, 0);
}

int keymap_is_down(KeymapAction act) {
    if (act < 0 || act >= KM_COUNT) return 0;
    if (InterlockedCompareExchange(&g_sdl_track_active, 0, 0)) {
        LONG tracked = InterlockedCompareExchange(&g_sdl_tracked_mask, 0, 0);
        if ((tracked >> act) & 1L) {
            return (InterlockedCompareExchange(&g_sdl_down_mask, 0, 0) >> act) & 1L;
        }
    }
    int vk = keymap_vk(act);
    if (!vk) return 0;
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

int keymap_is_ctrl_down(void) {
    if (InterlockedCompareExchange(&g_sdl_track_active, 0, 0)) {
        return InterlockedCompareExchange(&g_sdl_ctrl_mask, 0, 0) != 0;
    }
    for (int i = 0; i < 2; i++) {
        if (g_ctrl_vks[i] && (GetAsyncKeyState(g_ctrl_vks[i]) & 0x8000) != 0) return 1;
    }
    return 0;
}

void keymap_set_sdl_tracking(int active) {
    if (active) {
        sync_sdl_shadow_from_win32();
        InterlockedExchange(&g_sdl_track_active, 1);
    } else {
        InterlockedExchange(&g_sdl_track_active, 0);
    }
}

void keymap_on_sdl_focus_lost(void) {
    InterlockedExchange(&g_sdl_dual_bits, 0);
    InterlockedExchange(&g_sdl_ctrl_mask, 0);
    InterlockedExchange(&g_sdl_down_mask, 0);
}

void keymap_on_sdl_key(uint32_t scancode, int is_down) {
    LONG dual_bit = 0;
    if (scancode == 225u) dual_bit = DUAL_LSHIFT;
    else if (scancode == 229u) dual_bit = DUAL_RSHIFT;
    else if (scancode == 224u) dual_bit = DUAL_LCTRL;
    else if (scancode == 228u) dual_bit = DUAL_RCTRL;
    else if (scancode == 226u) dual_bit = DUAL_LALT;
    else if (scancode == 230u) dual_bit = DUAL_RALT;
    else if (scancode == 40u)  dual_bit = DUAL_RETURN;
    else if (scancode == 88u)  dual_bit = DUAL_KPRET;

    LONG dual = InterlockedCompareExchange(&g_sdl_dual_bits, 0, 0);
    if (dual_bit) {
        if (is_down) dual = InterlockedOr(&g_sdl_dual_bits, dual_bit) | dual_bit;
        else dual = InterlockedAnd(&g_sdl_dual_bits, ~dual_bit) & ~dual_bit;
        if (scancode == 224u) {
            if (is_down) InterlockedOr(&g_sdl_ctrl_mask, 1L);
            else InterlockedAnd(&g_sdl_ctrl_mask, ~1L);
        } else if (scancode == 228u) {
            if (is_down) InterlockedOr(&g_sdl_ctrl_mask, 2L);
            else InterlockedAnd(&g_sdl_ctrl_mask, ~2L);
        }
    }

    for (int i = 0; i < KM_COUNT; i++) {
        int vk = (int)InterlockedCompareExchange(&g_vk[i], 0, 0);
        if (!vk || !vk_matches_sdl_sc(vk, scancode)) continue;
        int bit_down = is_down;
        if (!is_down) {
            if (vk == VK_SHIFT)   bit_down = (dual & (DUAL_LSHIFT | DUAL_RSHIFT)) != 0;
            else if (vk == VK_CONTROL) bit_down = (dual & (DUAL_LCTRL | DUAL_RCTRL)) != 0;
            else if (vk == VK_MENU)    bit_down = (dual & (DUAL_LALT | DUAL_RALT)) != 0;
            else if (vk == VK_RETURN)  bit_down = (dual & (DUAL_RETURN | DUAL_KPRET)) != 0;
        }
        if (bit_down) InterlockedOr(&g_sdl_down_mask, (1L << i));
        else InterlockedAnd(&g_sdl_down_mask, ~(1L << i));
    }
}

void keymap_on_sdl_mouse(uint8_t button, int is_down) {
    for (int i = 0; i < KM_COUNT; i++) {
        int vk = (int)InterlockedCompareExchange(&g_vk[i], 0, 0);
        if (!vk || !vk_matches_sdl_mouse_btn(vk, button)) continue;
        if (is_down) InterlockedOr(&g_sdl_down_mask, (1L << i));
        else InterlockedAnd(&g_sdl_down_mask, ~(1L << i));
    }
}

const char *keymap_label(KeymapAction act) {
    static char out[32];
    if (act < 0 || act >= KM_COUNT) return "";
    AcquireSRWLockShared(&g_label_lock);
    snprintf(out, sizeof out, "%s", g_labels[act]);
    ReleaseSRWLockShared(&g_label_lock);
    return out;
}
