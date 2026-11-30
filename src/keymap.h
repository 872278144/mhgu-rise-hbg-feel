#pragma once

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
