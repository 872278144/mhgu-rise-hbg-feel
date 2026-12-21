#pragma once
#include <stddef.h>
#include <stdint.h>

#define PAD_INI_VERSION 5

#define PAD_SENS_MIN         0.50f
#define PAD_SENS_MAX         2.00f
#define PAD_SENS_STEP        0.05f
#define PAD_DEFAULT_CAM_SENS    1.00f
#define PAD_DEFAULT_AIM_SENS    1.00f
#define PAD_DEFAULT_CROUCH_SENS 1.00f

#define PAD_FUNC_TAP_MS_MIN     0
#define PAD_FUNC_TAP_MS_MAX     1000
#define PAD_FUNC_TAP_MS_DEFAULT 180

typedef enum PadSensKind {
    PAD_SENS_CAM = 0,
    PAD_SENS_AIM = 1,
    PAD_SENS_CROUCH = 2
} PadSensKind;

typedef enum PadLayout {
    PAD_LAYOUT_AUTO   = 0,
    PAD_LAYOUT_XBOX   = 1,
    PAD_LAYOUT_SWITCH = 2,
    PAD_LAYOUT_PS4    = 3
} PadLayout;

typedef struct RisePadDetectInfo {
    int sdl_ok;             /* 1 if SDL3.dll + SDL_GetGamepads + SDL_free resolved */
    int connected;          /* 1 if >=1 matching gamepad connected */
    uint32_t jid;           /* active SDL_JoystickID */
    int sdl_type;           /* SDL_GamepadType enum */
    uint16_t vid;           /* USB Vendor ID */
    uint16_t pid;           /* USB Product ID */
    PadLayout detected;     /* PAD_LAYOUT_XBOX / PAD_LAYOUT_SWITCH / PAD_LAYOUT_PS4 */
    char type_tag[16];      /* "xbox", "switch", "ps4", "unknown", "none" */
    char src[16];           /* "sdl", "vid", "fallback", "none" */
    char name[96];          /* SDL controller name */
} RisePadDetectInfo;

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
    PadLayout layout_mode; /* pad_layout: auto|xbox|switch|ps4 (display only, never alters bindings) */
    PadButton keys[PAD_ACT_COUNT][2];  /* primary/trigger physical button (1..14, or 0) */
    PadButton combo[PAD_ACT_COUNT][2]; /* modifier button for '+' chord (0=single, 1..14, or PAD_BTN_FUNC) */
    int has_menu_pos;
    int menu_pos_x;
    int menu_pos_y;
    float cam_sens;    /* pad_cam_sens: 0.50 ~ 2.00 (normal right-stick camera) */
    float aim_sens;    /* pad_aim_sens: 0.50 ~ 2.00 (LT aimed right-stick) */
    float crouch_sens; /* pad_crouch_sens: 0.50 ~ 2.00 (crouch-fire right-stick) */
    int func_tap_ms;   /* pad_func_tap_ms: <=ms tap on FUNC triggers native L camera reset (default 180, 0=off) */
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
    int art_on_func_warn;
    int action_override[PAD_ACT_COUNT];
    char action_note[PAD_ACT_COUNT][96];
    char art_func_warn_ui[160];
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
long pad_config_generation(void);
const char *pad_config_ini_path(void);

int pad_config_set_slot(PadAction act, int slot, PadButton btn,
                        char *err_buf, size_t err_sz);
int pad_config_set_slot_combo(PadAction act, int slot, PadButton btn,
                              PadButton mod_btn, char *err_buf, size_t err_sz);
int pad_config_set_menu_pos(int x, int y, char *err_buf, size_t err_sz);
float pad_sens_clamp(float v);
int pad_config_set_sens(PadSensKind kind, float val, int flush_disk,
                        char *err_buf, size_t err_sz);
int pad_config_set_layout(PadLayout mode, char *err_buf, size_t err_sz);
int pad_config_flush_ini(void);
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
long pad_gameopts_generation(void);
void pad_gameopts_set_for_test(const RiseGameOpts *opts);
void pad_eval_ownership(const PadConfig *cfg, const RiseGameOpts *opts,
                        RiseOwnership *out, int log_overrides);

typedef struct RiseGateDiag {
    int valid;
    char ctx[16];
    int weapon;
    int ui;
    int suppress;
    int fg;
    int overlay;
    int port;
    int nvars;
    int taken;
    char detail[32];
    uint32_t suppress_transitions;
    uint32_t overlay_suppress_transitions;
    uint32_t siege_sel_blocks;
    char last_gate_reason[128];
} RiseGateDiag;

typedef struct RiseArtStatus {
    int valid;
    int port_art_keys;
    char delivery[16];       /* "native" */
    uint16_t art_id[3];
    int16_t cur_gauge[3];
    int16_t max_gauge[3];
    int any_equipped;
} RiseArtStatus;

typedef struct RiseSensLive {
    int mode;                /* 0=CAM, 1=AIM, 2=CROUCH */
    float value;
} RiseSensLive;

void pad_diag_update_gate(const RiseGateDiag *diag);
void pad_diag_get_gate(RiseGateDiag *out);
void pad_diag_update_art(const RiseArtStatus *st);
void pad_diag_get_art(RiseArtStatus *out);
float pad_config_sens(int mode);
void pad_diag_get_sens_live(RiseSensLive *out);

const char *pad_layout_ini_name(PadLayout mode);
const char *pad_layout_ui_title(PadLayout eff);
int pad_layout_parse(const char *tok, PadLayout *out);
PadLayout pad_classify_controller(int sdl_type, uint16_t vid, uint16_t pid,
                                  const char **out_type_tag, const char **out_src);
PadLayout pad_effective_layout(const PadConfig *cfg);
const char *pad_button_label(PadButton b, PadLayout eff);
const char *pad_layout_menu_pair_label(PadLayout eff);
const char *pad_layout_menu_back_label(PadLayout eff);
int pad_layout_poll_sdl(int force_log);
void pad_layout_get_detect(RisePadDetectInfo *out);
void pad_layout_set_detect_for_test(const RisePadDetectInfo *det);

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
void pad_config_format_pair_ui(const PadConfig *cfg, PadButton btn, PadButton mod,
                               char *buf, size_t sz);
void pad_config_format_action(const PadConfig *cfg, PadAction a,
                              char *buf, size_t sz);
