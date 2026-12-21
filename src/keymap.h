#pragma once
#include <stdint.h>

typedef enum KeymapAction {
    KM_ATTACK_X = 0,
    KM_ATTACK_A,
    KM_CHORD_XA,
    KM_WEAPON_R,
    KM_ITEM_USE,
    KM_INTERACT,
    KM_DASH,
    KM_DODGE,
    KM_CROUCH,
    KM_FIELD_L,
    KM_FIELD_ZL,
    KM_FIELD_ZR,
    KM_COUNT
} KeymapAction;

void keymap_init(const char *module_dir);
int keymap_poll_reload(void);
int keymap_is_down(KeymapAction act);
int keymap_is_ctrl_down(void);
int keymap_vk(KeymapAction act);
const char *keymap_label(KeymapAction act);
void keymap_set_sdl_tracking(int active);
void keymap_on_sdl_key(uint32_t scancode, int is_down);
void keymap_on_sdl_mouse(uint8_t button, int is_down);
void keymap_on_sdl_focus_lost(void);
