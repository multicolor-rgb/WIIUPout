#include "../platform_wiiu.h"
#include "../platform.h"
#include "../utils.h"

#include "wiiu_options.h"
#include "menu.h"
#include "i18n.h"

#define OPTS(name) ((const char **)name[i18n_language])

static const char *opts_screen_modes[LANG_COUNT][5] = {
	[LANG_EN] = {"MIRROR", "CLEAN TV", "CLEAN PAD", "GAMEPAD ONLY", "TV ONLY"},
	[LANG_PL] = {"LUSTRO", "CZYSTY TV", "CZYSTY PAD", "TYLKO GAMEPAD", "TYLKO TV"},
};

static const char *opts_resolutions[] = {
	"320X180",
	"400X225",
	"480X270",
	"640X360",
	"800X450"
};

static const char *opts_details[LANG_COUNT][3] = {
	[LANG_EN] = {"LOW", "MEDIUM", "HIGH"},
	[LANG_PL] = {"NISKIE", "ŚREDNIE", "WYSOKIE"},
};

static const char *opts_gyro_modes[LANG_COUNT][3] = {
	[LANG_EN] = {"OFF", "HYBRID", "GYRO ONLY"},
	[LANG_PL] = {"WYŁ.", "HYBRYDA", "TYLKO ŻYRO"},
};

static const char *opts_gyro_sensitivity[] = {
	"1", "2", "3", "4", "5"
};

static const char *opts_off_on[LANG_COUNT][2] = {
	[LANG_EN] = {"OFF", "ON"},
	[LANG_PL] = {"WYŁ.", "WŁ."},
};

static void toggle_performance(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_performance(data);
}

static void toggle_screen_mode(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_screen_mode(data);
}

static void toggle_resolution(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_resolution(data);
}

static void toggle_detail(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_detail(data);
}

static void toggle_gyro_mode(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_gyro_mode(data);
}

static void toggle_gyro_sensitivity(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_gyro_sensitivity(data);
}

static void toggle_gyro_invert(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_gyro_invert(data);
}

static void button_gyro_recenter(menu_t *menu, int data) {
	(void)menu;
	(void)data;
	platform_gyro_recenter();
}

static void toggle_vibration(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_vibration(data);
}

static void toggle_auto_resolution(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_auto_resolution(data);
}

static void toggle_auto_throttle(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_auto_throttle(data);
}

static void toggle_touch_controls(menu_t *menu, int data) {
	(void)menu;
	wiiu_setting_set_touch_controls(data);
}

void wiiu_page_add_vibration_toggle(menu_page_t *page) {
	menu_page_add_toggle(page, wiiu_settings.vibration != 0, i18n(STR_VIBRATION),
		OPTS(opts_off_on), len(opts_off_on[0]), toggle_vibration);
}

static void setup_options_page(menu_page_t *page) {
	flags_set(page->layout_flags, MENU_VERTICAL | MENU_FIXED);
	page->title_pos = vec2i(-160, -100);
	page->title_anchor = UI_POS_MIDDLE | UI_POS_CENTER;
	page->items_pos = vec2i(-160, -60);
	page->items_anchor = UI_POS_MIDDLE | UI_POS_CENTER;
	page->block_width = 320;
}

void wiiu_page_display_init(menu_t *menu) {
	menu_page_t *page = menu_push(menu, i18n(STR_DISPLAY), NULL);
	setup_options_page(page);

	menu_page_add_toggle(page, wiiu_settings.performance != 0, i18n(STR_PERFORMANCE_MODE),
		OPTS(opts_off_on), len(opts_off_on[0]), toggle_performance);
	menu_page_add_toggle(page, wiiu_settings.screen_mode, i18n(STR_SCREEN_MODE),
		OPTS(opts_screen_modes), len(opts_screen_modes[0]), toggle_screen_mode);
	menu_page_add_toggle(page, wiiu_settings.resolution, i18n(STR_RENDER_RESOLUTION),
		opts_resolutions, len(opts_resolutions), toggle_resolution);
	menu_page_add_toggle(page, wiiu_settings.auto_resolution != 0, i18n(STR_AUTO_RESOLUTION),
		OPTS(opts_off_on), len(opts_off_on[0]), toggle_auto_resolution);
	menu_page_add_toggle(page, wiiu_settings.detail, i18n(STR_DETAILS),
		OPTS(opts_details), len(opts_details[0]), toggle_detail);
}

void wiiu_page_gyro_init(menu_t *menu) {
	menu_page_t *page = menu_push(menu, i18n(STR_GYRO), NULL);
	setup_options_page(page);

	menu_page_add_toggle(page, wiiu_settings.gyro_mode, i18n(STR_GYRO_STEERING),
		OPTS(opts_gyro_modes), len(opts_gyro_modes[0]), toggle_gyro_mode);
	menu_page_add_toggle(page, wiiu_settings.gyro_sensitivity, i18n(STR_SENSITIVITY),
		opts_gyro_sensitivity, len(opts_gyro_sensitivity), toggle_gyro_sensitivity);
	menu_page_add_toggle(page, wiiu_settings.gyro_invert, i18n(STR_INVERT_AXIS),
		OPTS(opts_off_on), len(opts_off_on[0]), toggle_gyro_invert);
	menu_page_add_button(page, 0, i18n(STR_RECENTER_GYRO), button_gyro_recenter);
}

void wiiu_page_gamepad_init(menu_t *menu) {
	menu_page_t *page = menu_push(menu, i18n(STR_GAMEPAD), NULL);
	setup_options_page(page);

	menu_page_add_toggle(page, wiiu_settings.touch_controls != 0, i18n(STR_TOUCH_CONTROLS),
		OPTS(opts_off_on), len(opts_off_on[0]), toggle_touch_controls);
	menu_page_add_toggle(page, wiiu_settings.auto_throttle != 0, i18n(STR_AUTO_THROTTLE),
		OPTS(opts_off_on), len(opts_off_on[0]), toggle_auto_throttle);
}
