#pragma once
#include <stddef.h>

typedef struct LeftdrawState {
    int drawn;
} LeftdrawState;

void leftdraw_state_reset(LeftdrawState *state);
int leftdraw_state_step(LeftdrawState *state, int weapon, int hunt_input_active,
                        int r_pressed, int sprint_pressed, int left_pressed);
const char *leftdraw_injection_command(void);
int leftdraw_append_command(const char *path);
int leftdraw_read_control_path(char *out, size_t out_size);

void leftdraw_start(int enabled);
void leftdraw_stop(void);
