#ifndef PLATFORM_WIIU_H
#define PLATFORM_WIIU_H

#include "types.h"

#define WIIU_SETTINGS_MAGIC   0x57555053u // "WUPS"
#define WIIU_SETTINGS_VERSION    5u
#define WIIU_SETTINGS_VERSION_V4 4u
#define WIIU_SETTINGS_VERSION_V3 3u
#define WIIU_SETTINGS_VERSION_V2 2u
#define WIIU_SETTINGS_VERSION_V1 1u

typedef enum {
	WIIU_SCREEN_MIRROR = 0,
	WIIU_SCREEN_CLEAN_TV,
	WIIU_SCREEN_CLEAN_PAD,
	WIIU_SCREEN_GAMEPAD_ONLY,
	WIIU_SCREEN_TV_ONLY,
	WIIU_SCREEN_MODE_COUNT
} wiiu_screen_mode_t;

typedef enum {
	WIIU_RES_320X180 = 0,
	WIIU_RES_400X225,
	WIIU_RES_480X270,
	WIIU_RES_640X360,
	WIIU_RES_800X450,
	WIIU_RES_COUNT
} wiiu_resolution_t;

typedef enum {
	WIIU_DETAIL_LOW = 0,
	WIIU_DETAIL_MEDIUM,
	WIIU_DETAIL_HIGH,
	WIIU_DETAIL_COUNT
} wiiu_detail_t;

typedef enum {
	WIIU_GYRO_OFF = 0,
	WIIU_GYRO_HYBRID,
	WIIU_GYRO_ONLY,
	WIIU_GYRO_MODE_COUNT
} wiiu_gyro_mode_t;

#define WIIU_GYRO_SENSITIVITY_COUNT 5

typedef struct {
	uint32_t magic;
	uint32_t version;
	uint32_t size;
	uint8_t screen_mode;
	uint8_t resolution;
	uint8_t detail;
	uint8_t gyro_mode;
	uint8_t gyro_sensitivity;
	uint8_t gyro_invert;
	uint8_t language;   // language_t (v2; was reserved[0] = 0 in v1)
	uint8_t vibration;  // OFF/ON (v3; was reserved = 0 in v1/v2)
	uint8_t performance; // OFF/ON (v4): TV-only preset, no second-screen work
	uint8_t auto_resolution; // OFF/ON (v5): dynamic drop below the selected maximum
	uint8_t auto_throttle;   // OFF/ON (v5): automatic thrust during a race
	uint8_t touch_controls;  // OFF/ON (v5): GamePad touchscreen menu gestures
} wiiu_settings_t;

// On-disk layout used by v1, v2 and v3 (20 bytes).
typedef struct {
	uint32_t magic;
	uint32_t version;
	uint32_t size;
	uint8_t screen_mode;
	uint8_t resolution;
	uint8_t detail;
	uint8_t gyro_mode;
	uint8_t gyro_sensitivity;
	uint8_t gyro_invert;
	uint8_t language;
	uint8_t vibration;
} wiiu_settings_v3_t;

// On-disk layout used by v4 (24 bytes: the three trailing bytes were padding).
typedef struct {
	uint32_t magic;
	uint32_t version;
	uint32_t size;
	uint8_t screen_mode;
	uint8_t resolution;
	uint8_t detail;
	uint8_t gyro_mode;
	uint8_t gyro_sensitivity;
	uint8_t gyro_invert;
	uint8_t language;
	uint8_t vibration;
	uint8_t performance;
	uint8_t reserved[3];
} wiiu_settings_v4_t;

extern wiiu_settings_t wiiu_settings;

void wiiu_settings_load(void);
void wiiu_settings_save(void);

void wiiu_setting_set_screen_mode(int mode);
void wiiu_setting_set_resolution(int resolution);
void wiiu_setting_set_detail(int detail);
void wiiu_setting_set_gyro_mode(int mode);
void wiiu_setting_set_gyro_sensitivity(int sensitivity);
void wiiu_setting_set_gyro_invert(int invert);
void wiiu_setting_set_language(int language);
void wiiu_setting_set_vibration(int enabled);
void wiiu_setting_set_performance(int enabled);
void wiiu_setting_set_auto_resolution(int enabled);
void wiiu_setting_set_auto_throttle(int enabled);
void wiiu_setting_set_touch_controls(int enabled);

vec2i_t wiiu_resolution_size(int resolution);
float wiiu_draw_distance(void);
int wiiu_particle_density(void);
bool wiiu_shadows_enabled(void);

#endif
