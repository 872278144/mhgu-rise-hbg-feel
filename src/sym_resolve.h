#ifndef RISEAIM_SYM_RESOLVE_H
#define RISEAIM_SYM_RESOLVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*SymLogFn)(const char *fmt, ...);

typedef enum SymGuestId {
    SYM_G_HBG_RETICLE_MODE = 0,
    SYM_G_HBG_MUZZLE_POS,
    SYM_G_HBG_AIM_ACT,
    SYM_G_CAMERA_STICK,
    SYM_G_AIM_CAMERA,
    SYM_G_STICK_HEADING,
    SYM_G_AIM_TURN,
    SYM_G_SET_ACTION,
    SYM_G_SET_ACTION_VT,
    SYM_G_ROOT_MOTION,
    SYM_G_ANIM_MOTION,
    SYM_G_BODY_TURN,
    SYM_G_FN_AMMO_BAR,
    SYM_G_FN_AMMO_SYNC,
    SYM_G_FN_AMMO_ADD,
    SYM_G_FN_PLAYER_INIT,
    SYM_G_FN_PL_NO_INPUT,
    SYM_G_FN_REQ_CLEAR,
    SYM_G_FN_ART_HOOK,
    SYM_G_FN_ART_READY,
    SYM_G_GAME_CTX,
    SYM_G_PLAYERS,
    SYM_G_OPTIONS,
    SYM_G_QUEST,
    SYM_G_COUNT
} SymGuestId;

typedef enum SymSource {
    SYM_SRC_NONE = 0,
    SYM_SRC_SIG,
    SYM_SRC_TABLE
} SymSource;

typedef struct SymEntryResult {
    uint32_t addr;
    uint32_t scans;
    uint32_t candidates;
    SymSource src;
} SymEntryResult;

typedef struct RiseAimGuestSyms {
    uint32_t hbg_reticle_mode;
    uint32_t hbg_muzzle_pos;
    uint32_t hbg_aim_act;
    uint32_t camera_stick;
    uint32_t aim_camera;
    uint32_t stick_heading;
    uint32_t aim_turn;
    uint32_t set_action;
    uint32_t set_action_vt;
    uint32_t root_motion;
    uint32_t anim_motion;
    uint32_t body_turn;
    uint32_t fn_ammo_bar;
    uint32_t fn_ammo_sync;
    uint32_t fn_ammo_add;
    uint32_t fn_player_init;
    uint32_t fn_pl_no_input;
    uint32_t fn_req_clear;
    uint32_t fn_art_hook;
    uint32_t fn_art_ready;
    uint32_t game_ctx;
    uint32_t players;
    uint32_t options;
    uint32_t quest;
    SymEntryResult meta[SYM_G_COUNT];
    uint32_t sig_count;
    uint32_t table_count;
    uint32_t fail_count;
} RiseAimGuestSyms;

typedef bool (*SymHostTakeTurn)(uint32_t inv, int32_t *dyaw, int32_t *dpitch);
typedef int  (*SymHostAimPitchTurn)(void *cpu, uint32_t cam, uint32_t player, uint32_t mode, int32_t dpitch);

typedef struct RiseAimMousecamBind {
    bool bound;
    const char *src;
    void *lock_ptr;
    volatile float *raw_x;
    volatile float *raw_y;
    volatile float *trail_x;
    volatile uint32_t *cam_ptr;
    volatile uint32_t *stick_runs;
    volatile uint32_t *aimcam_runs;
    SymHostTakeTurn take_turn;
    SymHostAimPitchTurn aim_pitch_turn;
} RiseAimMousecamBind;

typedef struct SymX64Detour {
    unsigned char *target;
    void *trampoline;
    unsigned char saved[32];
    size_t patch_len;
    volatile LONG installed;
} SymX64Detour;

extern RiseAimGuestSyms g_riseaim_syms;
extern RiseAimMousecamBind g_riseaim_mousecam;

/* Port version policy & host export validation */
typedef const char *(*SymNameFn)(int);
bool sym_check_input_layout(SymNameFn action, SymNameFn weapon, SymLogFn log_fn);
bool sym_is_known_port(const char *ver);
bool sym_init_port(const char *host_port_version, const char *ini_path, SymLogFn log_fn);
const char *sym_effective_port(void);
bool sym_port_is_known(void);
bool sym_port_accepted(void);
void sym_reset_for_test(void);

/* Guest symbol resolution: signature scan first, known-port table fallback */
/* Returns: 1 = resolved ok, 0 = guest memory not ready yet, -1 = failed (fail-closed) */
int sym_resolve_guest_once(SymLogFn log_fn);
int sym_guest_state(void);

/* Pure buffer scanner exposed for unit testing */
int sym_scan_guest_buffers(const uint8_t *text_buf, uint32_t text_base, uint32_t text_size,
                           const uint8_t *data_buf, uint32_t data_base, uint32_t data_size,
                           const char *port_ver, bool is_known,
                           RiseAimGuestSyms *out, SymLogFn log_fn);

/* Host mousecam internals binding (signature first, PE build table fallback) */
bool sym_bind_mousecam(HMODULE exe, SymLogFn log_fn);

/* Pure-export fallback take_turn when static take_turn cannot be resolved on unknown future builds */
bool sym_mousecam_fallback_take_turn(uint32_t inv, int32_t *dyaw, int32_t *dpitch);

/* Host cimgui symbol resolution: PE export first, then hle_lookup_impl thunk extraction */
int sym_resolve_cimgui_table(HMODULE exe, const char *const *names, int count,
                             void **out_ptrs, const char **out_src, SymLogFn log_fn);

/* Pure buffer helper exposed for unit testing cimgui thunk extractor */
int sym_extract_cimgui_from_thunks(const unsigned char *text_base, size_t text_size,
                                   const unsigned char *const *thunks, int count,
                                   int end_index, void **out_ptrs);

/* Host x86-64 prologue relocator detour */
int sym_build_x64_trampoline(const unsigned char *target, size_t min_bytes,
                             unsigned char *tramp_out, size_t tramp_cap,
                             size_t *out_copied, size_t *out_tramp_len);
bool sym_install_x64_detour(const char *name, unsigned char *target, const void *hook_fn,
                            size_t min_bytes, SymX64Detour *detour, SymLogFn log_fn);
void sym_remove_x64_detour(SymX64Detour *detour, SymLogFn log_fn);

#ifdef __cplusplus
}
#endif

#endif /* RISEAIM_SYM_RESOLVE_H */
