#ifndef WIIU_OPTIONS_H
#define WIIU_OPTIONS_H

#include "menu.h"

void wiiu_page_display_init(menu_t *menu);
void wiiu_page_gyro_init(menu_t *menu);
void wiiu_page_gamepad_init(menu_t *menu);
void wiiu_page_add_vibration_toggle(menu_page_t *page);

#endif
