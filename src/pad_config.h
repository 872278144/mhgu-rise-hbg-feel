#pragma once
#include <stddef.h>

typedef enum PadButton {
    PAD_BTN_NONE = 0,
    PAD_BTN_A,
    PAD_BTN_B,
    PAD_BTN_X,
    PAD_BTN_Y,
    PAD_BTN_LB,
    PAD_BTN_RB,
    PAD_BTN_LT,
    PAD_BTN_RT,
    PAD_BTN_L3,
    PAD_BTN_R3,
    PAD_BTN_DPAD_UP,
    PAD_BTN_DPAD_DOWN,
    PAD_BTN_DPAD_LEFT,
    PAD_BTN_DPAD_RIGHT,
    PAD_BTN_COUNT
} PadButton;

typedef enum PadAction {
    PAD_ACT_AIM = 0,
    PAD_ACT_SHOOT,
    PAD_ACT_SHEATHE,
    PAD_ACT_RELOAD,
    PAD_ACT_DODGE,
    PAD_ACT_INTERACT,
    PAD_ACT_RUN,
    PAD_ACT_WALK,
    PAD_ACT_AMMO_UP,
    PAD_ACT_AMMO_DOWN,
    PAD_ACT_ITEM_LEFT,
    PAD_ACT_ITEM_RIGHT,
    PAD_ACT_COUNT
} PadAction;

typedef struct PadConfig {
    int enabled;
    PadButton keys[PAD_ACT_COUNT][2];
    int has_error;
    int has_conflict;
    int status_is_err;
    char status_msg[256];
} PadConfig;

void pad_config_defaults(PadConfig *cfg);
void pad_config_init(const char *module_dir);
void pad_config_init_path(const char *ini_path);
int pad_config_poll_reload(void);
int pad_config_reload_now(void);
void pad_config_get(PadConfig *out);

int pad_config_set_slot(PadAction act, int slot, PadButton btn,
                        char *err_buf, size_t err_sz);
int pad_config_reset_defaults(char *err_buf, size_t err_sz);
int pad_config_parse_text(const char *ini_text, const PadConfig *fallback,
                          PadConfig *out);
size_t pad_config_format_section(const PadConfig *cfg, char *buf, size_t sz);

int pad_button_to_act_code(PadButton b);
PadButton pad_button_from_act_code(int code);
const char *pad_button_name(PadButton b);
int pad_button_parse(const char *tok, PadButton *out);
const char *pad_action_ini_key(PadAction a);
const char *pad_action_label(PadAction a);
void pad_config_format_action(const PadConfig *cfg, PadAction a,
                              char *buf, size_t sz);
