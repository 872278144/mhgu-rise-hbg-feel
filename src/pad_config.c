#include "pad_config.h"
#include "act_hook.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

extern void riseaim_log(const char *fmt, ...);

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
    {"b", PAD_BTN_B},
    {"east", PAD_BTN_B},
    {"padeast", PAD_BTN_B},
    {"x", PAD_BTN_X},
    {"west", PAD_BTN_X},
    {"padwest", PAD_BTN_X},
    {"y", PAD_BTN_Y},
    {"north", PAD_BTN_Y},
    {"padnorth", PAD_BTN_Y},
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
    [PAD_ACT_AIM]        = {"pad_aim",        "瞄准",      PAD_BTN_LT, PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_SHOOT]      = {"pad_shoot",      "射击",      PAD_BTN_RT, PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_SHEATHE]    = {"pad_sheathe",    "收刀",      PAD_BTN_X,  PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_RELOAD]     = {"pad_reload",     "装填",      PAD_BTN_Y,  PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_DODGE]      = {"pad_dodge",      "翻滚",      PAD_BTN_A,  PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_INTERACT]   = {"pad_interact",   "交互/确定", PAD_BTN_B,  PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_CROUCH]     = {"pad_crouch",     "蹲射",      PAD_BTN_B,  PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_SNEAK]      = {"pad_sneak",      "蹲下",      PAD_BTN_L3, PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_LOCK]       = {"pad_lock",       "锁定",      PAD_BTN_R3, PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_FUNC]       = {"pad_func",       "功能键",    PAD_BTN_LB, PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_RUN]        = {"pad_run",        "奔跑",      PAD_BTN_RB, PAD_BTN_NONE, PAD_BTN_NONE},
    [PAD_ACT_AMMO_UP]    = {"pad_ammo_up",    "切弹药上",  PAD_BTN_Y,  PAD_BTN_FUNC, PAD_BTN_NONE},
    [PAD_ACT_AMMO_DOWN]  = {"pad_ammo_down",  "切弹药下",  PAD_BTN_A,  PAD_BTN_FUNC, PAD_BTN_NONE},
    [PAD_ACT_ITEM_LEFT]  = {"pad_item_left",  "切道具左",  PAD_BTN_X,  PAD_BTN_FUNC, PAD_BTN_NONE},
    [PAD_ACT_ITEM_RIGHT] = {"pad_item_right", "切道具右",  PAD_BTN_B,  PAD_BTN_FUNC, PAD_BTN_NONE},
    [PAD_ACT_ART1]       = {"pad_art1",       "狩技1",     PAD_BTN_X,  PAD_BTN_RB,   PAD_BTN_NONE},
    [PAD_ACT_ART2]       = {"pad_art2",       "狩技2",     PAD_BTN_Y,  PAD_BTN_RB,   PAD_BTN_NONE},
    [PAD_ACT_ART3]       = {"pad_art3",       "狩技3",     PAD_BTN_B,  PAD_BTN_RB,   PAD_BTN_NONE},
};

static SRWLOCK g_pad_lock = SRWLOCK_INIT;
static PadConfig g_cfg;
static char g_ini_path[MAX_PATH];
static WIN32_FILE_ATTRIBUTE_DATA g_last_attr;
static int g_last_attr_valid;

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

const char *pad_button_name(PadButton b) {
    if (b < PAD_BTN_NONE || b >= PAD_BTN_COUNT) return "None";
    return k_buttons[b].canonical;
}

int pad_button_parse(const char *tok, PadButton *out) {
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
    PadButton k = cfg->keys[a][slot];
    PadButton m = cfg->combo[a][slot];
    if (k == PAD_BTN_NONE) {
        snprintf(buf, sz, "None");
    } else if (m == PAD_BTN_FUNC) {
        snprintf(buf, sz, "功能键 + %s", pad_button_name(k));
    } else if (m != PAD_BTN_NONE && m != k) {
        snprintf(buf, sz, "%s + %s", pad_button_name(m), pad_button_name(k));
    } else {
        snprintf(buf, sz, "%s", pad_button_name(k));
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
    cfg->enabled = 1;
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
    /* First reject any chord whose resolved modifier equals its trigger key (e.g., FUNC+LB when pad_func=LB) */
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
        if (pb == PAD_BTN_FUNC) return 0; /* FUNC alone is invalid; must be FUNC+<btn> */
        *out_btn = pb;
        *out_mod = PAD_BTN_NONE;
        return 1;
    }
    if (strchr(plus + 1, '+')) return 0; /* >2 keys in chord unsupported */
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

int pad_config_parse_text(const char *ini_text, const PadConfig *fallback,
                          PadConfig *out) {
    PadConfig parsed;
    pad_config_defaults(&parsed);

    PadConfig safe_base;
    if (fallback) {
        safe_base = *fallback;
    } else {
        pad_config_defaults(&safe_base);
    }

    if (ini_text && ini_text[0]) {
        char *copy = _strdup(ini_text);
        if (copy) {
            int in_gamepad = 0;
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
                    }
                    continue;
                }
                if (!in_gamepad) continue;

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
                if (strcmp(knorm, "enabled") == 0 || strcmp(knorm, "enable") == 0) {
                    parsed.enabled = (atoi(val) != 0) ? 1 : 0;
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
                    riseaim_log("[riseaim/pad] note: legacy key 'pad_walk' ignored (slow walk uses native stick tilt)\n");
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
                    /* All tokens invalid: retain default keys rather than breaking/crashing */
                    parsed.keys[act][0] = k_actions[act].def1;
                    parsed.keys[act][1] = k_actions[act].def2;
                    parsed.combo[act][0] = k_actions[act].def_mod1;
                    parsed.combo[act][1] = PAD_BTN_NONE;
                }
            }
            free(copy);
        }
    }

    parsed.has_menu_pos = (parsed.has_menu_pos == 3) ? 1 : 0;

    PadAction ca = PAD_ACT_AIM, cb = PAD_ACT_AIM;
    PadButton cbtn = PAD_BTN_NONE, cmod = PAD_BTN_NONE;
    if (check_conflicts_ex(&parsed, &ca, &cb, &cbtn, &cmod)) {
        char cdesc[32];
        if (cmod != PAD_BTN_NONE) {
            snprintf(cdesc, sizeof cdesc, "%s+%s", pad_button_name(cmod), pad_button_name(cbtn));
        } else {
            snprintf(cdesc, sizeof cdesc, "%s", pad_button_name(cbtn));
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
                     "[Gamepad]\r\nenabled=%d\r\n",
                     cfg ? cfg->enabled : 1);
    if (w > 0) pos += (size_t)w;
    for (int a = 0; a < PAD_ACT_COUNT && pos + 1 < sz; a++) {
        char v[64];
        pad_config_format_action(cfg, (PadAction)a, v, sizeof v);
        w = snprintf(buf + pos, sz - pos, "%s=%s\r\n", k_actions[a].ini_key, v);
        if (w > 0) pos += (size_t)w;
    }
    if (cfg && cfg->has_menu_pos && pos + 1 < sz) {
        w = snprintf(buf + pos, sz - pos,
                     "menu_pos_x=%d\r\nmenu_pos_y=%d\r\n",
                     cfg->menu_pos_x, cfg->menu_pos_y);
        if (w > 0) pos += (size_t)w;
    }
    return pos;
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

static int save_ini_locked(const PadConfig *cfg) {
    if (!g_ini_path[0]) return 0;
    char section[2048];
    pad_config_format_section(cfg, section, sizeof section);

    char *old = read_file_text(g_ini_path);
    size_t out_cap = (old ? strlen(old) : 0) + sizeof section + 128;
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
    }

    if (!replaced) {
        if (pos > 0 && out[pos - 1] != '\n') {
            out[pos++] = '\r';
            out[pos++] = '\n';
        }
        if (pos > 0) {
            out[pos++] = '\r';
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
    refresh_attr_locked();
    return wr == pos;
}

static void log_active_summary(const PadConfig *cfg, const char *tag) {
    char shoot_s[32], aim_s[32], sheathe_s[32], reload_s[32], dodge_s[32], interact_s[32], crouch_s[32];
    char sneak_s[32], lock_s[32], func_s[32], run_s[32];
    char au_s[32], ad_s[32], il_s[32], ir_s[32], a1_s[32], a2_s[32], a3_s[32];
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
    riseaim_log("[riseaim/pad] %s en=%d aim=%s shoot=%s sheathe=%s reload=%s dodge=%s interact=%s crouch=%s sneak=%s lock=%s func=%s run=%s\n",
                tag, cfg->enabled, aim_s, shoot_s, sheathe_s, reload_s, dodge_s, interact_s, crouch_s,
                sneak_s, lock_s, func_s, run_s);
    riseaim_log("[riseaim/pad] %s ammo=%s/%s item=%s/%s arts=%s/%s/%s\n",
                tag, au_s, ad_s, il_s, ir_s, a1_s, a2_s, a3_s);
}

static int load_from_disk_locked(int is_reload) {
    char *txt = read_file_text(g_ini_path);
    PadConfig next;
    int ok = pad_config_parse_text(txt ? txt : "", &g_cfg, &next);
    free(txt);
    g_cfg = next;
    refresh_attr_locked();
    if (!is_reload) {
        log_active_summary(&g_cfg, "init");
    } else if (ok) {
        log_active_summary(&g_cfg, "hot-reload");
    } else {
        riseaim_log("[riseaim/pad] hot-reload kept previous valid config due to conflict\n");
    }
    return ok;
}

void pad_config_init_path(const char *ini_path) {
    AcquireSRWLockExclusive(&g_pad_lock);
    pad_config_defaults(&g_cfg);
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

int pad_config_poll_reload(void) {
    if (!g_ini_path[0]) return 0;
    WIN32_FILE_ATTRIBUTE_DATA attr;
    if (!GetFileAttributesExA(g_ini_path, GetFileExInfoStandard, &attr)) return 0;

    AcquireSRWLockExclusive(&g_pad_lock);
    int changed = !g_last_attr_valid ||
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
        char cdesc[32];
        if (cmod != PAD_BTN_NONE) {
            snprintf(cdesc, sizeof cdesc, "%s+%s", pad_button_name(cmod), pad_button_name(cbtn));
        } else {
            snprintf(cdesc, sizeof cdesc, "%s", pad_button_name(cbtn));
        }
        char msg[256];
        snprintf(msg, sizeof msg, "CONFLICT: %s already bound to %s",
                 cdesc, k_actions[other].ini_key);
        if (err_buf && err_sz) snprintf(err_buf, err_sz, "%s", msg);
        g_cfg.has_conflict = 1;
        g_cfg.status_is_err = 1;
        snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg, "%s", msg);
        ReleaseSRWLockExclusive(&g_pad_lock);
        riseaim_log("[riseaim/pad] CONFLICT ui key=%s for %s already bound to %s (rejected)\n",
                    cdesc, k_actions[act].ini_key, k_actions[other].ini_key);
        return 0;
    }

    char vdesc[32];
    pad_config_format_slot(&cand, act, slot, vdesc, sizeof vdesc);
    if (slot == 1 && cand.keys[act][1] == PAD_BTN_NONE) {
        pad_config_format_slot(&cand, act, 0, vdesc, sizeof vdesc);
    }
    cand.has_conflict = 0;
    cand.has_error = 0;
    cand.status_is_err = 0;
    snprintf(cand.status_msg, sizeof cand.status_msg,
             "Saved: %s -> %s", k_actions[act].ini_key, vdesc);
    g_cfg = cand;
    int saved = save_ini_locked(&g_cfg);
    if (!saved && g_ini_path[0]) {
        snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg,
                 "Applied in memory (INI write failed)");
        g_cfg.status_is_err = 1;
    }
    ReleaseSRWLockExclusive(&g_pad_lock);
    riseaim_log("[riseaim/pad] rebind %s slot=%d -> %s (saved=%d)\n",
                k_actions[act].ini_key, slot, vdesc, saved);
    return 1;
}

int pad_config_set_slot(PadAction act, int slot, PadButton btn,
                        char *err_buf, size_t err_sz) {
    return pad_config_set_slot_combo(act, slot, btn, PAD_BTN_NONE, err_buf, err_sz);
}

int pad_config_set_menu_pos(int x, int y, char *err_buf, size_t err_sz) {
    if (err_buf && err_sz) err_buf[0] = '\0';
    AcquireSRWLockExclusive(&g_pad_lock);
    if (g_cfg.has_menu_pos && g_cfg.menu_pos_x == x && g_cfg.menu_pos_y == y) {
        ReleaseSRWLockExclusive(&g_pad_lock);
        return 1;
    }
    g_cfg.has_menu_pos = 1;
    g_cfg.menu_pos_x = x;
    g_cfg.menu_pos_y = y;
    int saved = save_ini_locked(&g_cfg);
    ReleaseSRWLockExclusive(&g_pad_lock);
    riseaim_log("[riseaim/padmenu] saved menu pos (%d, %d) saved=%d\n", x, y, saved);
    return saved;
}

int pad_config_reset_defaults(char *err_buf, size_t err_sz) {
    if (err_buf && err_sz) err_buf[0] = '\0';
    AcquireSRWLockExclusive(&g_pad_lock);
    int keep_pos = g_cfg.has_menu_pos;
    int keep_x = g_cfg.menu_pos_x;
    int keep_y = g_cfg.menu_pos_y;
    pad_config_defaults(&g_cfg);
    g_cfg.has_menu_pos = keep_pos;
    g_cfg.menu_pos_x = keep_x;
    g_cfg.menu_pos_y = keep_y;
    int saved = save_ini_locked(&g_cfg);
    snprintf(g_cfg.status_msg, sizeof g_cfg.status_msg,
             saved ? "Reset to Rise defaults (saved)" : "Reset to Rise defaults");
    g_cfg.status_is_err = 0;
    ReleaseSRWLockExclusive(&g_pad_lock);
    riseaim_log("[riseaim/pad] reset defaults saved=%d\n", saved);
    return 1;
}
