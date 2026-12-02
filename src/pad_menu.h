#pragma once

void pad_menu_start(int enabled);
void pad_menu_stop(void);
int pad_menu_is_capturing(void);
void pad_menu_feed_capture(int pad_btn);
void pad_menu_feed_capture_mask(unsigned int raw_mask, unsigned int cap_edges);
