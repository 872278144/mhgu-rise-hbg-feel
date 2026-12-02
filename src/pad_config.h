#pragma once
#include <stddef.h>
#include <stdint.h>

#define PAD_INI_VERSION 3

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
    PAD_BTN_FUNC,       /* symbolic modifier resolving to pad_func (not a physical button) */
    PAD_BTN_COUNT
} PadButton;

#define PAD_BTN_PHYS_COUNT PAD_BTN_FUNC

typedef enum PadAction {
    PAD_ACT_AIM = 0,
    PAD_ACT_SHOOT,
    PAD_ACT_SHEATHE,
    PAD_ACT_RELOAD,
    PAD_ACT_DODGE,
    PAD_ACT_INTERACT,
    PAD_ACT_CROUCH,
    PAD_ACT_SNEAK,
    PAD_ACT_LOCK,
    PAD_ACT_FUNC,
    PAD_ACT_RUN,
    PAD_ACT_AMMO_UP,
    PAD_ACT_AMMO_DOWN,
    PAD_ACT_ITEM_LEFT,
    PAD_ACT_ITEM_RIGHT,
    PAD_ACT_ART1,
    PAD_ACT_ART2,
    PAD_ACT_ART3,
    PAD_ACT_CHAT,
    PAD_ACT_COUNT
} PadAction;

typedef struct PadConfig {
    int ini_version;
    int enabled;
    PadButton keys[PAD_ACT_COUNT][2];  /* primary/trigger physical button (1..14, or 0) */
    PadButton combo[PAD_ACT_COUNT][2]; /* modifier button for '+' chord (0=single, 1..14, or PAD_BTN_FUNC) */
    int has_menu_pos;
    int menu_pos_x;
    int menu_pos_y;
    int migrated_from_legacy;
    int has_error;
    int has_conflict;
    int status_is_err;
    char status_msg[256];
} PadConfig;

typedef struct RiseGameOpts {
    int valid;
    uint8_t ctrl_type;       /* [options]+0x446C: 0..3 -> 类型1..类型4 */
    uint8_t plus_act;        /* [options]+0x446D: 0..1 -> 类型1..类型2 */
    uint8_t lr_act;          /* [options]+0x446E: 0..1 -> 类型1..类型2 */
    uint8_t rstick_act;      /* [options]+0x446F: 0..1 -> 类型1..类型2 */
    uint8_t minus_swap;      /* [options]+0x43FB: 0..1 */
    uint8_t target_cam_ctrl; /* [game_ctx]+0x06F: 0..1 -> 类型1..类型2 */
    uint8_t target_cam_act;  /* [game_ctx]+0x070: 0..2 -> 类型1..类型3 */
    uint8_t cam_terrain;     /* [game_ctx]+0x071: 0=OFF, 1=半自动, 2=ON */
    uint8_t bloom;           /* [game_ctx]+0x074: 0=OFF, 1=ON */
    int dpad_is_cam;         /* derived: 1=视角, 0=狩技 */
} RiseGameOpts;

typedef struct RiseOwnership {
    int taken_count;
    int override_count;
    int action_override[PAD_ACT_COUNT];
    char action_note[PAD_ACT_COUNT][96];
    char taken_ui[256];
    char native_kept_ui[256];
    char native_kept_log[160];
    char gameopt_ui[256];
    char gameopt_log[320];
} RiseOwnership;

void pad_config_defaults(PadConfig *cfg);
void pad_config_init(const char *module_dir);
void pad_config_init_path(const char *ini_path);
int pad_config_poll_reload(void);
int pad_config_reload_now(void);
void pad_config_get(PadConfig *out);
const char *pad_config_ini_path(void);

int pad_config_set_slot(PadAction act, int slot, PadButton btn,
                        char *err_buf, size_t err_sz);
int pad_config_set_slot_combo(PadAction act, int slot, PadButton btn,
                              PadButton mod_btn, char *err_buf, size_t err_sz);
int pad_config_set_menu_pos(int x, int y, char *err_buf, size_t err_sz);
int pad_config_reset_defaults(char *err_buf, size_t err_sz);
int pad_config_delete_local_ini(char *err_buf, size_t err_sz);
int pad_config_is_deleted(void);
int pad_config_export_diagnostics(char *out_path, size_t out_sz);

int pad_config_parse_text(const char *ini_text, const PadConfig *fallback,
                          PadConfig *out);
size_t pad_config_format_section(const PadConfig *cfg, char *buf, size_t sz);
size_t pad_config_format_full_default_ini(char *buf, size_t sz);

int pad_gameopts_compute_dpad_is_cam(uint8_t ctrl_type, uint8_t rstick_act);
int pad_gameopts_poll(RiseGameOpts *out);
void pad_gameopts_get(RiseGameOpts *out);
void pad_gameopts_set_for_test(const RiseGameOpts *opts);
void pad_eval_ownership(const PadConfig *cfg, const RiseGameOpts *opts,
                        RiseOwnership *out, int log_overrides);

int pad_button_to_act_code(PadButton b);
PadButton pad_button_from_act_code(int code);
const char *pad_button_name(PadButton b);
int pad_button_parse(const char *tok, PadButton *out);
const char *pad_action_ini_key(PadAction a);
const char *pad_action_label(PadAction a);
void pad_config_format_slot(const PadConfig *cfg, PadAction a, int slot,
                            char *buf, size_t sz);
void pad_config_format_slot_ui(const PadConfig *cfg, PadAction a, int slot,
                               char *buf, size_t sz);
void pad_config_format_action(const PadConfig *cfg, PadAction a,
                              char *buf, size_t sz);
