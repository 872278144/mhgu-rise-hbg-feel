/* Minimal C declarations for the public MHGU Forge 2 plugin interface.
 * See https://github.com/Fexty12573/forge/tree/main/include/forge
 * A plugin runs in the game's ARM32 environment on both ports. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define PUBLIC __attribute__((visibility("default")))
typedef struct {
    uint16_t major, minor, patch;
    char name[64];
} PluginInfo;
typedef struct {
    void *target, *detour, *original, *context, **cell;
    bool has_context;
} ForgeHook;
_Static_assert(sizeof(void *) == 4 && sizeof(ForgeHook) == 24, "Forge requires AArch32");
_Static_assert(sizeof(PluginInfo) == 70, "plugin metadata");

extern PUBLIC uint32_t forge_mem_getMainTextAddr(void);
extern PUBLIC uint32_t forge_mem_getMainDataAddr(void);
extern PUBLIC uint32_t forge_mem_getMainRodataAddr(void);
extern PUBLIC ForgeHook forge_hook_create(void *event, void *handler, void **previous);
extern PUBLIC void forge_log(int level, const char *fmt, ...);
extern PUBLIC bool forge_graphics_isMenuVisible(void);
extern PUBLIC void forge_input_getStickL(float *x, float *y);
extern PUBLIC bool igCheckbox(const char *label, bool *value);
extern PUBLIC bool igCollapsingHeader_TreeNodeFlags(const char *label, int flags);
extern PUBLIC void igTextUnformatted(const char *text, const char *end);
extern PUBLIC void igSeparator(void);
