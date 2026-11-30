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
static char g_labels[KM_COUNT][32];
static SRWLOCK g_label_lock = SRWLOCK_INIT;
static char g_ini_path[MAX_PATH];
static WIN32_FILE_ATTRIBUTE_DATA g_last_attr;
static int g_last_attr_valid;
static int g_ctrl_vks[2];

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
    int vk = keymap_vk(act);
    if (!vk) return 0;
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}

int keymap_is_ctrl_down(void) {
    for (int i = 0; i < 2; i++) {
        if (g_ctrl_vks[i] && (GetAsyncKeyState(g_ctrl_vks[i]) & 0x8000) != 0) return 1;
    }
    return 0;
}

const char *keymap_label(KeymapAction act) {
    static char out[32];
    if (act < 0 || act >= KM_COUNT) return "";
    AcquireSRWLockShared(&g_label_lock);
    snprintf(out, sizeof out, "%s", g_labels[act]);
    ReleaseSRWLockShared(&g_label_lock);
    return out;
}
