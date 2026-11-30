#pragma once
#include <stdint.h>

int leftdraw_fast_should_inject_on_edge(int rising, int falling,
                                        int snapshot_valid, int drawn);
uint64_t leftdraw_fast_retry_frame(uint64_t injected_frame);

void leftdraw_fast_start(int enabled);
void leftdraw_fast_stop(void);
