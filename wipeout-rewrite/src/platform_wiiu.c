/*
 * Nintendo Wii U (Cafe OS / Aroma) platform backend.
 *
 * Video:  the game's software rasterizer draws into an RGBA8888 streaming
 *         texture. A TV target and a GamePad target are presented through
 *         SDL2's Wii U GX2 renderer. The two outputs can show the same frame
 *         (mirror), a clean scene on one side and the HUD on the other, or
 *         be disabled independently.
 * Input:  GamePad through wut's VPAD API (buttons, sticks and gyroscope);
 *         Wii U Pro Controller and Classic Controller through SDL's raw
 *         joystick API.
 * Audio:  Wii U AX audio, 44.1 kHz stereo signed 16-bit big-endian.
 * Lifecycle: SDL's Wii U video driver owns ProcUI and sends SDL_QUIT when the
 *         app must exit. While in the background we stop rendering and pause
 *         audio, but keep pumping SDL events so ProcUI can do its job.
 */

#include <SDL.h>

#include <coreinit/cache.h>
#include <coreinit/debug.h>
#include <gx2/display.h>
#include <vpad/input.h>
#include <sys/stat.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "platform_wiiu.h"
#include "input.h"
#include "system.h"
#include "wipeout/i18n.h"
#include "render.h"
#include "utils.h"
#include "mem.h"

#define WIIU_BASE_WIDTH       400
#define WIIU_BASE_HEIGHT      225
#define WIIU_MAX_WIDTH        800
#define WIIU_MAX_HEIGHT       450
#define WIIU_MAX_JOYSTICKS    8
#define WIIU_AUDIO_SAMPLES    2048
#define WIIU_AUDIO_FREQ       44100
#define WIIU_STICK_DEADZONE   0.18f
#define WIIU_GYRO_DEADZONE_DEG 3.0f
#define WIIU_VPAD_SAMPLES     16
#define WIIU_RUMBLE_BYTES     15
#define WIIU_RUMBLE_BITS_HZ   120
#define WIIU_RUMBLE_MAX_SEC   1.0f

// wut's devoptab exposes the SD card as fs:/vol/external01. Saves live under
// the new WIIUpout folder; files from the old wipeout folder are copied once.
#define CONTENT_ROOT          "fs:/vol/content/"
#define SD_ROOT_FS            "fs:/vol/external01/wiiu/apps/wipeout/"
#define SAVE_DIR_FS           "fs:/vol/external01/wiiu/apps/WIIUpout/saves/"
#define LEGACY_SAVE_DIR_FS    "fs:/vol/external01/wiiu/apps/wipeout/saves/"
#define SETTINGS_FILE_NAME    "wiiu_settings.dat"

typedef enum {
	OUTPUT_OFF = 0,
	OUTPUT_FULL,
	OUTPUT_CLEAN,
	OUTPUT_BLANK // present only to perform the frame's scanbuffer swap
} output_kind_t;

typedef struct {
	SDL_Window *window;
	SDL_Renderer *renderer;
	SDL_Texture *full_texture;
	SDL_Texture *clean_texture;
} wiiu_target_t;

static bool wants_to_exit = false;
static bool in_background = false;
static bool video_ready = false;
static uint64_t perf_freq = 0;

static wiiu_target_t tv_target;
static wiiu_target_t pad_target;
static bool tv_available = false;
static bool pad_available = false;

static int render_width = WIIU_BASE_WIDTH;
static int render_height = WIIU_BASE_HEIGHT;
static int current_resolution = WIIU_RES_400X225;
static bool resolution_pending = false;
static int pending_effective_resolution = -1;
static uint64_t auto_res_frame_start = 0;
static double auto_res_frame_time = 0.0;
static int auto_res_frame_count = 0;
static int auto_res_slow_windows = 0;
static int auto_res_fast_windows = 0;
static bool screenshot_requested = false;

// All streaming textures are allocated once at WIIU_MAX_WIDTH x WIIU_MAX_HEIGHT.
// Resolution changes only alter the logical render size and the presented
// source rectangle, so changing options never allocates/destroys GPU textures.
static SDL_mutex *settings_mutex = NULL;
static SDL_cond *settings_cond = NULL;
static SDL_Thread *settings_writer = NULL;
static bool settings_writer_running = false;
static bool settings_dirty = false;
static bool settings_quit = false;
static uint64_t settings_queued_generation = 0;
static uint64_t settings_saved_generation = 0;
static wiiu_settings_t settings_pending;
static SDL_mutex *storage_mutex = NULL;

// One locked streaming texture is the software renderer target. The other
// output (when active) is fed from a CPU copy.
static void *screenbuffer_pixels = NULL;
static int32_t screenbuffer_pitch = WIIU_BASE_WIDTH * (int32_t)sizeof(rgba_t);
static bool screenbuffer_locked = false;
static wiiu_target_t *primary_target = NULL;

static rgba_t fallback_pixels[WIIU_MAX_WIDTH * WIIU_MAX_HEIGHT]
	__attribute__((aligned(32)));
static rgba_t clean_pixels[WIIU_MAX_WIDTH * WIIU_MAX_HEIGHT]
	__attribute__((aligned(32)));

static bool frame_has_clean = false;
static bool frame_overlay_active = false;

// Output layout is latched once per frame in platform_prepare_frame(). The
// input-driven settings change mid-frame, but a frame must be rendered and
// presented with one consistent target/layout.
static output_kind_t frame_tv_kind = OUTPUT_OFF;
static output_kind_t frame_pad_kind = OUTPUT_OFF;
static wiiu_target_t *frame_primary_target = NULL;
static bool output_tv_enabled = false;
static bool output_pad_enabled = false;
static bool output_reassert_pending = true;

static SDL_Joystick *joysticks[WIIU_MAX_JOYSTICKS];
static int joysticks_len = 0;
static bool joysticks_dirty = false;

static VPADStatus vpad_latest;
static bool vpad_l3_was_down = false;
static bool vpad_has_state = false;
static bool vpad_has_angle = false;
static bool touch_was_down = false;
static bool touch_gesture_consumed = false;
static uint16_t touch_start_x = 0;
static uint16_t touch_start_y = 0;
static double touch_start_time = 0.0;
static bool gyro_recenter_pending = true;
static bool gyro_race_active = false;
static float gyro_neutral = 0.0f;
static float gyro_steering = 0.0f;
static double gyro_last_poll = 0.0;

static uint8_t rumble_pattern[WIIU_RUMBLE_BYTES] __attribute__((aligned(32)));
static bool rumble_active = false;
static float rumble_strength = 0.0f;
static double rumble_until = 0.0;

static void rumble_tick(void);

static SDL_AudioDeviceID audio_device = 0;
static void (*audio_callback)(float *buffer, uint32_t len) = NULL;
static float audio_mix_buffer[WIIU_AUDIO_SAMPLES * 2 + 64];

wiiu_settings_t wiiu_settings;


// -----------------------------------------------------------------------------
// Settings

static const struct {
	int width;
	int height;
} resolution_table[WIIU_RES_COUNT] = {
	[WIIU_RES_320X180] = {320, 180},
	[WIIU_RES_400X225] = {400, 225},
	[WIIU_RES_480X270] = {480, 270},
	[WIIU_RES_640X360] = {640, 360},
	[WIIU_RES_800X450] = {800, 450},
};

vec2i_t wiiu_resolution_size(int resolution) {
	if (resolution < 0 || resolution >= WIIU_RES_COUNT) {
		resolution = WIIU_RES_400X225;
	}
	return vec2i(resolution_table[resolution].width, resolution_table[resolution].height);
}

float wiiu_draw_distance(void) {
	switch (wiiu_settings.detail) {
		case WIIU_DETAIL_LOW:    return 40000.0f;
		case WIIU_DETAIL_MEDIUM: return 52000.0f;
		case WIIU_DETAIL_HIGH:
		default:                 return RENDER_FADEOUT_FAR;
	}
}

int wiiu_particle_density(void) {
	switch (wiiu_settings.detail) {
		case WIIU_DETAIL_LOW:    return 0;
		case WIIU_DETAIL_MEDIUM: return 50;
		case WIIU_DETAIL_HIGH:
		default:                 return 100;
	}
}

bool wiiu_shadows_enabled(void) {
	return wiiu_settings.detail != WIIU_DETAIL_LOW;
}

// v1, v2 and v3 share the same 20-byte layout (v2/v3 reuse reserved bytes).
_Static_assert(sizeof(wiiu_settings_v3_t) == 20, "wiiu_settings_v3_t layout changed");
_Static_assert(sizeof(wiiu_settings_v4_t) == 24, "wiiu_settings_v4_t layout changed");
_Static_assert(sizeof(wiiu_settings_t) == 24, "wiiu_settings_t layout changed");

static void settings_set_defaults(void) {
	memset(&wiiu_settings, 0, sizeof(wiiu_settings));
	wiiu_settings.magic = WIIU_SETTINGS_MAGIC;
	wiiu_settings.version = WIIU_SETTINGS_VERSION;
	wiiu_settings.size = sizeof(wiiu_settings);
	wiiu_settings.screen_mode = WIIU_SCREEN_MIRROR;
	wiiu_settings.resolution = WIIU_RES_400X225;
	wiiu_settings.detail = WIIU_DETAIL_HIGH;
	wiiu_settings.gyro_mode = WIIU_GYRO_OFF;
	wiiu_settings.gyro_sensitivity = 2;
	wiiu_settings.gyro_invert = 0;
	wiiu_settings.language = LANG_EN;
	wiiu_settings.vibration = 0;
	wiiu_settings.performance = 0;
	wiiu_settings.auto_resolution = 0;
	wiiu_settings.auto_throttle = 0;
	wiiu_settings.touch_controls = 0;
}

static bool settings_base_fields_valid(
	uint8_t screen_mode, uint8_t resolution, uint8_t detail,
	uint8_t gyro_mode, uint8_t gyro_sensitivity, uint8_t gyro_invert
) {
	return screen_mode < WIIU_SCREEN_MODE_COUNT &&
		resolution < WIIU_RES_COUNT &&
		detail < WIIU_DETAIL_COUNT &&
		gyro_mode < WIIU_GYRO_MODE_COUNT &&
		gyro_sensitivity < WIIU_GYRO_SENSITIVITY_COUNT &&
		gyro_invert <= 1;
}

static bool settings_fields_valid(const wiiu_settings_t *s) {
	return s->magic == WIIU_SETTINGS_MAGIC &&
		s->version == WIIU_SETTINGS_VERSION &&
		s->size == sizeof(wiiu_settings_t) &&
		settings_base_fields_valid(s->screen_mode, s->resolution, s->detail,
			s->gyro_mode, s->gyro_sensitivity, s->gyro_invert) &&
		s->language < LANG_COUNT &&
		s->vibration <= 1 &&
		s->performance <= 1 &&
		s->auto_resolution <= 1 &&
		s->auto_throttle <= 1 &&
		s->touch_controls <= 1;
}


// -----------------------------------------------------------------------------
// Filesystem helpers

static bool strip_trailing_slashes(char *path) {
	size_t len = strlen(path);
	while (len > 0 && path[len - 1] == '/') {
		path[--len] = '\0';
	}
	return len > 0;
}

static bool asset_exists_at(const char *root, const char *name) {
	char path[512];
	int written = snprintf(path, sizeof(path), "%s%s", root, name);
	if (written <= 0 || written >= (int)sizeof(path)) {
		return false;
	}
	if (!strip_trailing_slashes(path)) {
		return false;
	}

	struct stat st;
	return stat(path, &st) == 0;
}

// Returns true and fills out_path when an asset is found. Search order:
//   1. embedded WUHB content: fs:/vol/content/
//   2. SD card: fs:/vol/external01/wiiu/apps/wipeout/ (logical sd:/wiiu/apps/wipeout/)
static bool resolve_asset(const char *name, char *out_path, size_t out_size) {
	if (asset_exists_at(CONTENT_ROOT, name)) {
		snprintf(out_path, out_size, "%s%s", CONTENT_ROOT, name);
		return true;
	}
	if (asset_exists_at(SD_ROOT_FS, name)) {
		snprintf(out_path, out_size, "%s%s", SD_ROOT_FS, name);
		return true;
	}

	// Keep the primary path as the fallback so the error message points at
	// the expected location.
	snprintf(out_path, out_size, "%s%s", CONTENT_ROOT, name);
	return false;
}

static void ensure_save_directory(void) {
	static const char *dirs[] = {
		"fs:/vol/external01/wiiu",
		"fs:/vol/external01/wiiu/apps",
		"fs:/vol/external01/wiiu/apps/WIIUpout",
		"fs:/vol/external01/wiiu/apps/WIIUpout/saves",
	};
	for (unsigned int i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
		// An already-present directory returns an error; that is fine.
		(void)mkdir(dirs[i], 0777);
	}
}

// Copy a file from the old "wipeout/saves" location once, so existing
// progress and settings survive the rename to WIIUpout.
static bool migrate_legacy_file(const char *name) {
	char legacy[512];
	char current[512];
	snprintf(legacy, sizeof(legacy), "%s%s", LEGACY_SAVE_DIR_FS, name);
	snprintf(current, sizeof(current), "%s%s", SAVE_DIR_FS, name);

	if (file_exists(current) || !file_exists(legacy)) {
		return file_exists(current);
	}

	uint32_t length = 0;
	uint8_t *bytes = file_load(legacy, &length);
	if (!bytes) {
		return false;
	}

	ensure_save_directory();
	if (storage_mutex) SDL_LockMutex(storage_mutex);
	file_store(current, bytes, (int32_t)length);
	if (storage_mutex) SDL_UnlockMutex(storage_mutex);
	mem_temp_free(bytes);
	printf("save: migrated legacy %s\n", name);
	return true;
}

static bool resolve_save_path(const char *name, char *out_path, size_t out_size) {
	migrate_legacy_file(name);

	char candidate[512];
	snprintf(candidate, sizeof(candidate), "%s%s", SAVE_DIR_FS, name);
	if (file_exists(candidate)) {
		snprintf(out_path, out_size, "%s", candidate);
		return true;
	}

	snprintf(out_path, out_size, "%s%s", SAVE_DIR_FS, name);
	return false;
}

static void wiiu_settings_write(const wiiu_settings_t *source) {
	wiiu_settings_t snapshot = *source;
	snapshot.magic = WIIU_SETTINGS_MAGIC;
	snapshot.version = WIIU_SETTINGS_VERSION;
	snapshot.size = sizeof(snapshot);

	char path[512];
	snprintf(path, sizeof(path), "%s%s", SAVE_DIR_FS, SETTINGS_FILE_NAME);
	if (storage_mutex) SDL_LockMutex(storage_mutex);
	ensure_save_directory();
	file_store(path, &snapshot, sizeof(snapshot));
	if (storage_mutex) SDL_UnlockMutex(storage_mutex);
}

void wiiu_settings_save(void) {
	wiiu_settings_write(&wiiu_settings);
}

// All option toggles only update the in-memory settings and queue a snapshot.
// A low-priority SDL thread writes the latest snapshot to the SD card, so no
// input handler, pause transition or scene change ever blocks on filesystem I/O.
static int SDLCALL settings_writer_main(void *data) {
	(void)data;
	SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
	SDL_LockMutex(settings_mutex);
	for (;;) {
		while (!settings_dirty && !settings_quit) {
			SDL_CondWait(settings_cond, settings_mutex);
		}
		if (settings_quit && !settings_dirty) {
			break;
		}
		wiiu_settings_t snapshot = settings_pending;
		uint64_t generation = settings_queued_generation;
		settings_dirty = false;
		SDL_UnlockMutex(settings_mutex);

		wiiu_settings_write(&snapshot);

		SDL_LockMutex(settings_mutex);
		settings_saved_generation = generation;
		SDL_CondBroadcast(settings_cond);
		if (settings_quit && !settings_dirty) {
			break;
		}
	}
	SDL_UnlockMutex(settings_mutex);
	return 0;
}

static void settings_start_async(void) {
	if (!settings_mutex) {
		settings_mutex = SDL_CreateMutex();
	}
	if (!settings_cond) {
		settings_cond = SDL_CreateCond();
	}
	if (!settings_mutex || !settings_cond) {
		printf("settings: async writer unavailable, saving synchronously\n");
		return;
	}
	settings_writer = SDL_CreateThread(settings_writer_main, "settings-writer", NULL);
	if (!settings_writer) {
		printf("settings: could not start writer thread: %s\n", SDL_GetError());
		return;
	}
	settings_writer_running = true;
}

static void settings_flush_blocking(void) {
	if (!settings_writer_running || !settings_mutex || !settings_cond) {
		return;
	}
	SDL_LockMutex(settings_mutex);
	uint64_t target = settings_queued_generation;
	while (settings_saved_generation < target) {
		SDL_CondWait(settings_cond, settings_mutex);
	}
	SDL_UnlockMutex(settings_mutex);
}

static void settings_stop_async(void) {
	if (!settings_writer_running) {
		return;
	}
	settings_flush_blocking();
	SDL_LockMutex(settings_mutex);
	settings_quit = true;
	SDL_CondSignal(settings_cond);
	SDL_UnlockMutex(settings_mutex);
	SDL_WaitThread(settings_writer, NULL);
	settings_writer = NULL;
	settings_writer_running = false;
	SDL_DestroyCond(settings_cond);
	SDL_DestroyMutex(settings_mutex);
	settings_cond = NULL;
	settings_mutex = NULL;
}

static void settings_mark_dirty(void) {
	if (!settings_writer_running || !settings_mutex) {
		wiiu_settings_save();
		return;
	}
	SDL_LockMutex(settings_mutex);
	settings_pending = wiiu_settings;
	settings_queued_generation++;
	settings_dirty = true;
	SDL_CondSignal(settings_cond);
	SDL_UnlockMutex(settings_mutex);
}

void wiiu_settings_load(void) {
	settings_set_defaults();

	uint32_t length = 0;
	uint8_t *bytes = platform_load_userdata(SETTINGS_FILE_NAME, &length);
	if (bytes) {
		if (length == sizeof(wiiu_settings_t)) {
			wiiu_settings_t loaded;
			memcpy(&loaded, bytes, sizeof(loaded));
			if (settings_fields_valid(&loaded)) {
				wiiu_settings = loaded;
			}
			else if (loaded.magic == WIIU_SETTINGS_MAGIC &&
				loaded.size == sizeof(wiiu_settings_v4_t) &&
				loaded.version == WIIU_SETTINGS_VERSION_V4 &&
				settings_base_fields_valid(loaded.screen_mode, loaded.resolution, loaded.detail,
					loaded.gyro_mode, loaded.gyro_sensitivity, loaded.gyro_invert) &&
				loaded.language < LANG_COUNT &&
				loaded.vibration <= 1 &&
				loaded.performance <= 1) {
				// v4 has the same 24-byte size (three trailing padding
				// bytes); new v5 options default to OFF.
				wiiu_settings_t upgraded;
				memset(&upgraded, 0, sizeof(upgraded));
				upgraded.magic = WIIU_SETTINGS_MAGIC;
				upgraded.version = WIIU_SETTINGS_VERSION;
				upgraded.size = sizeof(upgraded);
				upgraded.screen_mode = loaded.screen_mode;
				upgraded.resolution = loaded.resolution;
				upgraded.detail = loaded.detail;
				upgraded.gyro_mode = loaded.gyro_mode;
				upgraded.gyro_sensitivity = loaded.gyro_sensitivity;
				upgraded.gyro_invert = loaded.gyro_invert;
				upgraded.language = loaded.language;
				upgraded.vibration = loaded.vibration;
				upgraded.performance = loaded.performance;
				upgraded.auto_resolution = 0;
				upgraded.auto_throttle = 0;
				upgraded.touch_controls = 0;
				wiiu_settings = upgraded;
				wiiu_settings_save();
				printf("settings: migrated wiiu settings to v5 (auto options OFF)\n");
			}
			else {
				printf("settings: invalid wiiu settings, using defaults\n");
			}
		}
		else if (length == sizeof(wiiu_settings_v3_t)) {
			// v1-v3 files have the old 20-byte layout. Migrate them to v5;
			// performance mode (v4) and the v5 options default to OFF.
			wiiu_settings_v3_t old;
			memcpy(&old, bytes, sizeof(old));
			if (old.magic == WIIU_SETTINGS_MAGIC &&
				old.size == sizeof(wiiu_settings_v3_t) &&
				(old.version == WIIU_SETTINGS_VERSION_V1 ||
				 old.version == WIIU_SETTINGS_VERSION_V2 ||
				 old.version == WIIU_SETTINGS_VERSION_V3) &&
				settings_base_fields_valid(old.screen_mode, old.resolution, old.detail,
					old.gyro_mode, old.gyro_sensitivity, old.gyro_invert) &&
				old.vibration <= 1) {
				wiiu_settings_t upgraded;
				memset(&upgraded, 0, sizeof(upgraded));
				upgraded.magic = WIIU_SETTINGS_MAGIC;
				upgraded.version = WIIU_SETTINGS_VERSION;
				upgraded.size = sizeof(upgraded);
				upgraded.screen_mode = old.screen_mode;
				upgraded.resolution = old.resolution;
				upgraded.detail = old.detail;
				upgraded.gyro_mode = old.gyro_mode;
				upgraded.gyro_sensitivity = old.gyro_sensitivity;
				upgraded.gyro_invert = old.gyro_invert;
				upgraded.language = old.language;
				// v1 stored zero in what is now the language byte; keep the
				// old settings and migrate them with English selected.
				if (old.version == WIIU_SETTINGS_VERSION_V1 || upgraded.language >= LANG_COUNT) {
					upgraded.language = LANG_EN;
				}
				// v1/v2 used the last byte as reserved (always 0); vibration
				// was introduced in v3 and defaults to OFF.
				upgraded.vibration = (old.version == WIIU_SETTINGS_VERSION_V3) ? old.vibration : 0;
				upgraded.performance = 0;
				upgraded.auto_resolution = 0;
				upgraded.auto_throttle = 0;
				upgraded.touch_controls = 0;
				wiiu_settings = upgraded;
				wiiu_settings_save();
				printf("settings: migrated wiiu settings to v5 (new options OFF)\n");
			}
			else {
				printf("settings: invalid legacy wiiu settings, using defaults\n");
			}
		}
		else {
			printf("settings: unexpected wiiu settings size %u, using defaults\n", (unsigned)length);
		}
		mem_temp_free(bytes);
	}

	i18n_set_language((language_t)wiiu_settings.language);

	current_resolution = wiiu_settings.resolution;
	vec2i_t size = wiiu_resolution_size(current_resolution);
	render_width = size.x;
	render_height = size.y;
	printf("settings: screen %u, resolution %dx%d, detail %u, gyro %u, vibration %u, performance %u, auto_res %u, auto_throttle %u, touch %u\n",
		(unsigned)wiiu_settings.screen_mode, render_width, render_height,
		(unsigned)wiiu_settings.detail, (unsigned)wiiu_settings.gyro_mode,
		(unsigned)wiiu_settings.vibration, (unsigned)wiiu_settings.performance,
		(unsigned)wiiu_settings.auto_resolution, (unsigned)wiiu_settings.auto_throttle,
		(unsigned)wiiu_settings.touch_controls);
}

void wiiu_setting_set_screen_mode(int mode) {
	if (mode < 0 || mode >= WIIU_SCREEN_MODE_COUNT) {
		return;
	}
	wiiu_settings.screen_mode = (uint8_t)mode;
	settings_mark_dirty();
	// The new layout is latched at the start of the next frame.
}

void wiiu_setting_set_resolution(int resolution) {
	if (resolution < 0 || resolution >= WIIU_RES_COUNT) {
		return;
	}
	if (wiiu_settings.resolution != resolution || current_resolution != resolution) {
		wiiu_settings.resolution = (uint8_t)resolution;
		pending_effective_resolution = -1;
		resolution_pending = true;
		auto_res_slow_windows = 0;
		auto_res_fast_windows = 0;
		settings_mark_dirty();
	}
}

void wiiu_setting_set_detail(int detail) {
	if (detail < 0 || detail >= WIIU_DETAIL_COUNT) {
		return;
	}
	wiiu_settings.detail = (uint8_t)detail;
	settings_mark_dirty();
}

void wiiu_setting_set_gyro_mode(int mode) {
	if (mode < 0 || mode >= WIIU_GYRO_MODE_COUNT) {
		return;
	}
	bool was_off = wiiu_settings.gyro_mode == WIIU_GYRO_OFF;
	wiiu_settings.gyro_mode = (uint8_t)mode;
	if (was_off && mode != WIIU_GYRO_OFF) {
		platform_gyro_recenter();
	}
	settings_mark_dirty();
}

void wiiu_setting_set_gyro_sensitivity(int sensitivity) {
	if (sensitivity < 0 || sensitivity >= WIIU_GYRO_SENSITIVITY_COUNT) {
		return;
	}
	wiiu_settings.gyro_sensitivity = (uint8_t)sensitivity;
	settings_mark_dirty();
}

void wiiu_setting_set_gyro_invert(int invert) {
	wiiu_settings.gyro_invert = invert ? 1 : 0;
	settings_mark_dirty();
}

void wiiu_setting_set_language(int language) {
	if (language < 0 || language >= LANG_COUNT) {
		return;
	}
	wiiu_settings.language = (uint8_t)language;
	i18n_set_language((language_t)language);
	settings_mark_dirty();
}

void wiiu_setting_set_vibration(int enabled) {
	enabled = enabled ? 1 : 0;
	bool was_enabled = wiiu_settings.vibration != 0;
	wiiu_settings.vibration = (uint8_t)enabled;
	settings_mark_dirty();

	if (!enabled) {
		platform_rumble_stop();
	}
	else if (!was_enabled) {
		// Short confirmation pulse when the player turns vibration on.
		platform_rumble(0.55f, 0.18f);
	}
}

void wiiu_setting_set_performance(int enabled) {
	enabled = enabled ? 1 : 0;
	if (wiiu_settings.performance == enabled) {
		return;
	}
	wiiu_settings.performance = (uint8_t)enabled;
	settings_mark_dirty();
}

void wiiu_setting_set_auto_resolution(int enabled) {
	enabled = enabled ? 1 : 0;
	if (wiiu_settings.auto_resolution == enabled) {
		return;
	}
	wiiu_settings.auto_resolution = (uint8_t)enabled;
	pending_effective_resolution = -1;
	if (!enabled) {
		// Return to the selected resolution immediately when auto is disabled.
		resolution_pending = true;
	}
	auto_res_slow_windows = 0;
	auto_res_fast_windows = 0;
	settings_mark_dirty();
}

void wiiu_setting_set_auto_throttle(int enabled) {
	enabled = enabled ? 1 : 0;
	if (wiiu_settings.auto_throttle == enabled) {
		return;
	}
	wiiu_settings.auto_throttle = (uint8_t)enabled;
	settings_mark_dirty();
}

void wiiu_setting_set_touch_controls(int enabled) {
	enabled = enabled ? 1 : 0;
	if (wiiu_settings.touch_controls == enabled) {
		return;
	}
	wiiu_settings.touch_controls = (uint8_t)enabled;
	if (!enabled) {
		touch_was_down = false;
		touch_gesture_consumed = false;
	}
	settings_mark_dirty();
}


// -----------------------------------------------------------------------------
// Platform API: misc

void platform_exit(void) {
	wants_to_exit = true;
}

double platform_now(void) {
	uint64_t counter = SDL_GetPerformanceCounter();
	return (double)counter / (double)perf_freq;
}

bool platform_get_fullscreen(void) {
	// Wii U output is always fullscreen.
	return true;
}

void platform_set_fullscreen(bool fullscreen) {
	(void)fullscreen;
}


// -----------------------------------------------------------------------------
// Platform API: assets and user data

bool platform_asset_exists(const char *name) {
	char path[512];
	return resolve_asset(name, path, sizeof(path));
}

FILE *platform_open_asset(const char *name, const char *mode) {
	char path[512];
	if (!resolve_asset(name, path, sizeof(path))) {
		return NULL;
	}
	return fopen(path, mode);
}

uint8_t *platform_load_asset(const char *name, uint32_t *bytes_read) {
	char path[512];
	resolve_asset(name, path, sizeof(path));
	printf("asset: %s\n", path);
	return file_load(path, bytes_read);
}

uint8_t *platform_load_userdata(const char *name, uint32_t *bytes_read) {
	char path[512];
	if (!resolve_save_path(name, path, sizeof(path))) {
		*bytes_read = 0;
		return NULL;
	}
	return file_load(path, bytes_read);
}

uint32_t platform_store_userdata(const char *name, void *bytes, int32_t len) {
	char path[512];
	snprintf(path, sizeof(path), "%s%s", SAVE_DIR_FS, name);
	if (storage_mutex) SDL_LockMutex(storage_mutex);
	ensure_save_directory();
	uint32_t stored = file_store(path, bytes, len);
	if (storage_mutex) SDL_UnlockMutex(storage_mutex);
	return stored;
}


// -----------------------------------------------------------------------------
// Audio
//
// The Wii U SDL audio backend only outputs S16MSB through AX. The game's mixer
// produces interleaved float samples, so convert them here. The callback runs
// on SDL's audio thread and is fed 2048-frame buffers, which is large enough
// to survive slow software-rendered frames without underruns while keeping
// latency comfortably below 50 ms.

static void SDLCALL platform_audio_callback(void *userdata, Uint8 *stream, int len) {
	(void)userdata;
	int16_t *out = (int16_t *)stream;
	uint32_t total_samples = (uint32_t)len / (uint32_t)sizeof(int16_t);

	if (!audio_callback) {
		memset(stream, 0, (size_t)len);
		return;
	}

	uint32_t done = 0;
	while (done < total_samples) {
		uint32_t chunk = total_samples - done;
		if (chunk > (uint32_t)(sizeof(audio_mix_buffer) / sizeof(audio_mix_buffer[0]))) {
			chunk = (uint32_t)(sizeof(audio_mix_buffer) / sizeof(audio_mix_buffer[0]));
		}

		audio_callback(audio_mix_buffer, chunk);

		for (uint32_t i = 0; i < chunk; i++) {
			float s = audio_mix_buffer[i];
			if (s != s) {
				s = 0.0f;
			}
			else if (s > 1.0f) {
				s = 1.0f;
			}
			else if (s < -1.0f) {
				s = -1.0f;
			}
			// PowerPC is big-endian, so storing an int16_t writes MSB first,
			// matching AUDIO_S16MSB / AX LPCM16.
			out[done + i] = (int16_t)(s * 32767.0f);
		}
		done += chunk;
	}
}

void platform_set_audio_mix_cb(void (*cb)(float *buffer, uint32_t len)) {
	audio_callback = cb;
	if (audio_device != 0 && !in_background) {
		SDL_PauseAudioDevice(audio_device, 0);
	}
}

void platform_audio_lock(void) {
	if (audio_device != 0) {
		SDL_LockAudioDevice(audio_device);
	}
}

void platform_audio_unlock(void) {
	if (audio_device != 0) {
		SDL_UnlockAudioDevice(audio_device);
	}
}

static void platform_audio_init(void) {
	SDL_AudioSpec want;
	SDL_AudioSpec have;
	SDL_zero(want);
	SDL_zero(have);

	want.freq = WIIU_AUDIO_FREQ;
	want.format = AUDIO_S16MSB;
	want.channels = 2;
	want.samples = WIIU_AUDIO_SAMPLES;
	want.callback = platform_audio_callback;
	want.userdata = NULL;

	audio_device = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if (audio_device == 0) {
		printf("audio: SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
		return;
	}

	printf("audio: %d Hz, %u channels, %u samples, format 0x%04x\n",
		have.freq, (unsigned int)have.channels, (unsigned int)have.samples, have.format);

	// Keep the device paused until the game installs its mixer callback.
	SDL_PauseAudioDevice(audio_device, 1);
}

static void platform_audio_cleanup(void) {
	if (audio_device != 0) {
		SDL_PauseAudioDevice(audio_device, 1);
		SDL_CloseAudioDevice(audio_device);
		audio_device = 0;
	}
}


// -----------------------------------------------------------------------------
// Video: software framebuffer -> two GX2 targets (TV and GamePad)

vec2i_t platform_screen_size(void) {
	return vec2i(render_width, render_height);
}

static SDL_Texture *create_stream_texture(SDL_Renderer *renderer, int width, int height) {
	SDL_Texture *texture = SDL_CreateTexture(
		renderer,
		SDL_PIXELFORMAT_RGBA8888, // bytes R,G,B,A on big-endian Wii U
		SDL_TEXTUREACCESS_STREAMING,
		width, height
	);
	if (!texture) {
		printf("video: SDL_CreateTexture(%dx%d) failed: %s\n", width, height, SDL_GetError());
		return NULL;
	}
	SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_NONE);
	SDL_SetTextureScaleMode(texture, SDL_ScaleModeLinear);
	return texture;
}

static bool create_target(
	wiiu_target_t *target,
	const char *title,
	Uint32 flags,
	int display_index,
	int width, int height
) {
	SDL_zero(*target);
	target->window = SDL_CreateWindow(
		title,
		SDL_WINDOWPOS_UNDEFINED_DISPLAY(display_index), SDL_WINDOWPOS_UNDEFINED_DISPLAY(display_index),
		width, height,
		SDL_WINDOW_SHOWN | flags
	);
	if (!target->window) {
		printf("video: SDL_CreateWindow(%s) failed: %s\n", title, SDL_GetError());
		return false;
	}

	// Do not request PRESENTVSYNC: the CPU software renderer is the bottleneck,
	// and a 60 Hz swap wait only quantizes slow frames down to 30/20/15 fps.
	target->renderer = SDL_CreateRenderer(target->window, -1, SDL_RENDERER_ACCELERATED);
	if (!target->renderer) {
		printf("video: accelerated renderer for %s failed (%s), retrying default\n", title, SDL_GetError());
		target->renderer = SDL_CreateRenderer(target->window, -1, 0);
	}
	if (!target->renderer) {
		printf("video: SDL_CreateRenderer(%s) failed: %s\n", title, SDL_GetError());
		SDL_DestroyWindow(target->window);
		SDL_zero(*target);
		return false;
	}

	SDL_RendererInfo info;
	SDL_zero(info);
	if (SDL_GetRendererInfo(target->renderer, &info) == 0) {
		printf("video: %s renderer '%s'\n", title, info.name);
	}
	return true;
}

static void destroy_target(wiiu_target_t *target) {
	if (target->clean_texture) {
		SDL_DestroyTexture(target->clean_texture);
		target->clean_texture = NULL;
	}
	if (target->full_texture) {
		SDL_DestroyTexture(target->full_texture);
		target->full_texture = NULL;
	}
	if (target->renderer) {
		SDL_DestroyRenderer(target->renderer);
		target->renderer = NULL;
	}
	if (target->window) {
		SDL_DestroyWindow(target->window);
		target->window = NULL;
	}
}

static bool recreate_source_textures(int width, int height) {
	SDL_Texture *tv_full = NULL;
	SDL_Texture *tv_clean = NULL;
	SDL_Texture *pad_full = NULL;
	SDL_Texture *pad_clean = NULL;

	if (tv_available) {
		tv_full = create_stream_texture(tv_target.renderer, width, height);
		tv_clean = create_stream_texture(tv_target.renderer, width, height);
		if (!tv_full || !tv_clean) {
			goto fail;
		}
	}
	// Keep GamePad textures allocated even in performance mode. They are
	// created once at the maximum size, so switching performance mode never
	// has to destroy/recreate GPU textures and cannot hitch the menu.
	if (pad_available) {
		pad_full = create_stream_texture(pad_target.renderer, width, height);
		pad_clean = create_stream_texture(pad_target.renderer, width, height);
		if (!pad_full || !pad_clean) {
			goto fail;
		}
	}

	if (tv_available) {
		if (tv_target.full_texture) SDL_DestroyTexture(tv_target.full_texture);
		if (tv_target.clean_texture) SDL_DestroyTexture(tv_target.clean_texture);
		tv_target.full_texture = tv_full;
		tv_target.clean_texture = tv_clean;
	}
	if (pad_available) {
		if (pad_target.full_texture) SDL_DestroyTexture(pad_target.full_texture);
		if (pad_target.clean_texture) SDL_DestroyTexture(pad_target.clean_texture);
		pad_target.full_texture = pad_full;
		pad_target.clean_texture = pad_clean;
	}
	return true;

fail:
	if (tv_full) SDL_DestroyTexture(tv_full);
	if (tv_clean) SDL_DestroyTexture(tv_clean);
	if (pad_full) SDL_DestroyTexture(pad_full);
	if (pad_clean) SDL_DestroyTexture(pad_clean);
	printf("video: failed to reallocate %dx%d streaming textures\n", width, height);
	return false;
}

static void platform_video_init(void) {
	int tv_width = 1280;
	int tv_height = 720;

	SDL_DisplayMode mode;
	SDL_zero(mode);
	if (SDL_GetCurrentDisplayMode(0, &mode) == 0 && mode.w > 0 && mode.h > 0) {
		tv_width = mode.w;
		tv_height = mode.h;
	}
	printf("video: TV output %dx%d\n", tv_width, tv_height);

	int pad_width = 854;
	int pad_height = 480;
	SDL_zero(mode);
	if (SDL_GetCurrentDisplayMode(1, &mode) == 0 && mode.w > 0 && mode.h > 0) {
		pad_width = mode.w;
		pad_height = mode.h;
	}
	printf("video: GamePad output %dx%d\n", pad_width, pad_height);

	// Smooth upscale from the software framebuffer. Must be set before the
	// renderers create their internal window textures.
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");

	tv_available = create_target(
		&tv_target, SYSTEM_WINDOW_NAME,
		SDL_WINDOW_WIIU_TV_ONLY, 0, tv_width, tv_height
	);
	if (!tv_available) {
		return;
	}

	// The TV target is the frame's swap driver. The GamePad target never
	// swaps by itself (unless the TV target failed to initialize).
	Uint32 pad_flags = SDL_WINDOW_WIIU_GAMEPAD_ONLY;
	if (tv_available) {
		pad_flags |= SDL_WINDOW_WIIU_PREVENT_SWAP;
	}
	pad_available = create_target(
		&pad_target, "WIIUpout GamePad",
		pad_flags, 1, pad_width, pad_height
	);
	if (!pad_available) {
		printf("video: GamePad target unavailable, falling back to TV mirror\n");
	}

	vec2i_t size = wiiu_resolution_size(wiiu_settings.resolution);
	current_resolution = wiiu_settings.resolution;
	render_width = size.x;
	render_height = size.y;

	if (!recreate_source_textures(WIIU_MAX_WIDTH, WIIU_MAX_HEIGHT)) {
		return;
	}

	video_ready = true;
	output_reassert_pending = true;
	printf("video: render resolution %dx%d, screen mode %u, performance %u\n",
		render_width, render_height, (unsigned)wiiu_settings.screen_mode,
		(unsigned)wiiu_settings.performance);

	SDL_SetRenderDrawColor(tv_target.renderer, 0, 0, 0, 255);
	SDL_RenderClear(tv_target.renderer);
}

static void platform_video_cleanup(void) {
	video_ready = false;
	tv_available = false;
	pad_available = false;
	destroy_target(&pad_target);
	destroy_target(&tv_target);
	primary_target = NULL;
	screenbuffer_pixels = NULL;
	screenbuffer_locked = false;
}

// Requested output layout for the current screen mode (before CLEAN fallback).
static void get_base_output_kinds(output_kind_t *tv_kind, output_kind_t *pad_kind) {
	*tv_kind = OUTPUT_OFF;
	*pad_kind = OUTPUT_OFF;

	if (!tv_available && !pad_available) {
		return;
	}
	// Performance mode is a TV-only preset: full frame on TV, no GamePad
	// output at all, regardless of the saved screen mode.
	if (wiiu_settings.performance && tv_available) {
		*tv_kind = OUTPUT_FULL;
		*pad_kind = OUTPUT_OFF;
		return;
	}
	if (!pad_available) {
		*tv_kind = OUTPUT_FULL;
		return;
	}
	if (!tv_available) {
		*pad_kind = OUTPUT_FULL;
		return;
	}

	switch (wiiu_settings.screen_mode) {
		case WIIU_SCREEN_CLEAN_TV:
			*tv_kind = OUTPUT_CLEAN;
			*pad_kind = OUTPUT_FULL;
			break;
		case WIIU_SCREEN_CLEAN_PAD:
			*tv_kind = OUTPUT_FULL;
			*pad_kind = OUTPUT_CLEAN;
			break;
		case WIIU_SCREEN_GAMEPAD_ONLY:
			*pad_kind = OUTPUT_FULL;
			break;
		case WIIU_SCREEN_TV_ONLY:
			*tv_kind = OUTPUT_FULL;
			break;
		case WIIU_SCREEN_MIRROR:
		default:
			*tv_kind = OUTPUT_FULL;
			*pad_kind = OUTPUT_FULL;
			break;
	}
}

// CLEAN outputs fall back to the full frame when a gameplay menu is visible or
// no clean snapshot was made.
static void get_frame_output_kinds(output_kind_t *tv_kind, output_kind_t *pad_kind) {
	*tv_kind = frame_tv_kind;
	*pad_kind = frame_pad_kind;
	if (*tv_kind == OUTPUT_CLEAN && (frame_overlay_active || !frame_has_clean)) {
		*tv_kind = OUTPUT_FULL;
	}
	if (*pad_kind == OUTPUT_CLEAN && (frame_overlay_active || !frame_has_clean)) {
		*pad_kind = OUTPUT_FULL;
	}
}

// Newly enabled outputs are enabled before their first present. Disabling and
// the re-assert after SDL's first present / HOME return happen after present,
// so GX2 state is never touched while a frame is being drawn.
static void outputs_enable_before_present(bool tv_on, bool pad_on, bool reassert) {
	if (tv_on && (reassert || !output_tv_enabled)) {
		GX2SetTVEnable(true);
		output_tv_enabled = true;
	}
	if (pad_on && (reassert || !output_pad_enabled)) {
		GX2SetDRCEnable(true);
		output_pad_enabled = true;
	}
}

static void outputs_apply_after_present(bool tv_on, bool pad_on, bool reassert) {
	if (reassert) {
		GX2SetTVEnable(tv_on);
		GX2SetDRCEnable(pad_on);
		output_tv_enabled = tv_on;
		output_pad_enabled = pad_on;
		output_reassert_pending = false;
		return;
	}
	if (!tv_on && output_tv_enabled) {
		GX2SetTVEnable(false);
		output_tv_enabled = false;
	}
	if (!pad_on && output_pad_enabled) {
		GX2SetDRCEnable(false);
		output_pad_enabled = false;
	}
}

static wiiu_target_t *select_primary_target(void) {
	if (wiiu_settings.performance && tv_available) {
		return &tv_target;
	}
	if (!pad_available) {
		return &tv_target;
	}
	if (!tv_available) {
		return &pad_target;
	}
	switch (wiiu_settings.screen_mode) {
		case WIIU_SCREEN_CLEAN_TV:
		case WIIU_SCREEN_GAMEPAD_ONLY:
			return &pad_target;
		case WIIU_SCREEN_MIRROR:
		case WIIU_SCREEN_CLEAN_PAD:
		case WIIU_SCREEN_TV_ONLY:
		default:
			return &tv_target;
	}
}

static void apply_render_resolution(int resolution) {
	if (!video_ready || resolution < 0 || resolution >= WIIU_RES_COUNT) {
		return;
	}

	vec2i_t size = wiiu_resolution_size(resolution);
	current_resolution = resolution;
	if (size.x == render_width && size.y == render_height) {
		return;
	}

	// Streaming textures are already max-sized; only the logical framebuffer
	// dimensions change. This is safe at any frame boundary, including while
	// the main menu or the pause menu is open.
	render_width = size.x;
	render_height = size.y;
	render_set_screen_size(vec2i(render_width, render_height));
	printf("video: render resolution changed to %dx%d%s\n", render_width, render_height,
		wiiu_settings.auto_resolution ? " (auto)" : "");
}

static void apply_pending_resolution(void) {
	if (!video_ready) {
		return;
	}
	if (resolution_pending) {
		resolution_pending = false;
		pending_effective_resolution = -1;
		apply_render_resolution(wiiu_settings.resolution);
		return;
	}
	if (pending_effective_resolution >= 0) {
		int target = pending_effective_resolution;
		pending_effective_resolution = -1;
		apply_render_resolution(target);
	}
}

// Dynamic resolution: when AUTO RESOLUTION is on, the selected resolution is
// treated as a maximum and the effective size steps down while the averaged
// frame time is too high, then recovers when there is headroom again.
static void update_auto_resolution(double frame_seconds) {
	if (!video_ready || !wiiu_settings.auto_resolution) {
		auto_res_frame_time = 0.0;
		auto_res_frame_count = 0;
		auto_res_slow_windows = 0;
		auto_res_fast_windows = 0;
		return;
	}
	if (frame_seconds <= 0.0 || frame_seconds > 0.25) {
		// Ignore stalls such as HOME transitions or scene loading.
		return;
	}

	auto_res_frame_time += frame_seconds;
	auto_res_frame_count++;
	if (auto_res_frame_count < 24) {
		return;
	}

	double average = auto_res_frame_time / (double)auto_res_frame_count;
	auto_res_frame_time = 0.0;
	auto_res_frame_count = 0;
	int max_res = wiiu_settings.resolution;
	if (max_res < 0 || max_res >= WIIU_RES_COUNT) {
		max_res = WIIU_RES_400X225;
	}

	if (average > 0.026) {
		auto_res_fast_windows = 0;
		auto_res_slow_windows++;
		if (auto_res_slow_windows >= 1 && current_resolution > 0) {
			pending_effective_resolution = current_resolution - 1;
			auto_res_slow_windows = 0;
		}
	}
	else if (average < 0.0175) {
		auto_res_slow_windows = 0;
		auto_res_fast_windows++;
		if (auto_res_fast_windows >= 3 && current_resolution < max_res) {
			pending_effective_resolution = current_resolution + 1;
			auto_res_fast_windows = 0;
		}
	}
	else {
		auto_res_slow_windows = 0;
		auto_res_fast_windows = 0;
	}
}

static void put_le16(uint8_t *dst, uint16_t value) {
	dst[0] = (uint8_t)(value & 0xff);
	dst[1] = (uint8_t)((value >> 8) & 0xff);
}

static void put_le32(uint8_t *dst, uint32_t value) {
	dst[0] = (uint8_t)(value & 0xff);
	dst[1] = (uint8_t)((value >> 8) & 0xff);
	dst[2] = (uint8_t)((value >> 16) & 0xff);
	dst[3] = (uint8_t)((value >> 24) & 0xff);
}

static void save_screenshot_bmp(const void *pixels, int32_t pitch) {
	if (!pixels || render_width <= 0 || render_height <= 0) {
		return;
	}

	char dir[512];
	snprintf(dir, sizeof(dir), "%sscreenshots", SAVE_DIR_FS);
	if (storage_mutex) SDL_LockMutex(storage_mutex);
	ensure_save_directory();
	(void)mkdir(dir, 0777);

	char path[512];
	bool found = false;
	for (int i = 0; i < 1000; i++) {
		snprintf(path, sizeof(path), "%s/shot_%03d.bmp", dir, i);
		if (!file_exists(path)) {
			found = true;
			break;
		}
	}
	if (!found) {
		printf("screenshot: no free filename\n");
		if (storage_mutex) SDL_UnlockMutex(storage_mutex);
		return;
	}

	const int width = render_width;
	const int height = render_height;
	const int row_stride = (width * 3 + 3) & ~3;
	const uint32_t image_size = (uint32_t)row_stride * (uint32_t)height;
	const uint32_t file_size = 54u + image_size;

	uint8_t header[54];
	memset(header, 0, sizeof(header));
	header[0] = 'B';
	header[1] = 'M';
	put_le32(header + 2, file_size);
	put_le32(header + 10, 54);
	put_le32(header + 14, 40);
	put_le32(header + 18, (uint32_t)width);
	put_le32(header + 22, (uint32_t)height);
	put_le16(header + 26, 1);
	put_le16(header + 28, 24);
	put_le32(header + 34, image_size);
	put_le32(header + 38, 2835);
	put_le32(header + 42, 2835);

	uint8_t *row = malloc((size_t)row_stride);
	FILE *file = row ? fopen(path, "wb") : NULL;
	if (file) {
		fwrite(header, 1, sizeof(header), file);
		const uint8_t *src = (const uint8_t *)pixels;
		for (int y = height - 1; y >= 0; y--) {
			memset(row, 0, (size_t)row_stride);
			const rgba_t *line = (const rgba_t *)(src + (size_t)y * (size_t)pitch);
			for (int x = 0; x < width; x++) {
				row[x * 3 + 0] = line[x].b;
				row[x * 3 + 1] = line[x].g;
				row[x * 3 + 2] = line[x].r;
			}
			fwrite(row, 1, (size_t)row_stride, file);
		}
		fclose(file);
		printf("screenshot: saved %s\n", path);
		OSReport("wipeout: screenshot saved %s\n", path);
	}
	else {
		printf("screenshot: could not write %s\n", path);
	}
	free(row);
	if (storage_mutex) SDL_UnlockMutex(storage_mutex);
}

void platform_request_screenshot(void) {
	screenshot_requested = true;
}

static void platform_prepare_frame(void) {
	rumble_tick();
	apply_pending_resolution();
	auto_res_frame_start = SDL_GetPerformanceCounter();

	frame_has_clean = false;
	frame_overlay_active = false;
	screenbuffer_locked = false;
	screenbuffer_pixels = fallback_pixels;
	screenbuffer_pitch = render_width * (int32_t)sizeof(rgba_t);
	primary_target = NULL;
	frame_primary_target = NULL;
	frame_tv_kind = OUTPUT_OFF;
	frame_pad_kind = OUTPUT_OFF;

	if (!video_ready) {
		return;
	}

	get_base_output_kinds(&frame_tv_kind, &frame_pad_kind);
	primary_target = select_primary_target();
	frame_primary_target = primary_target;
	if (!primary_target || !primary_target->full_texture) {
		primary_target = NULL;
		frame_primary_target = NULL;
		return;
	}

	void *pixels = NULL;
	int pitch = 0;
	if (SDL_LockTexture(primary_target->full_texture, NULL, &pixels, &pitch) == 0 && pixels && pitch > 0) {
		screenbuffer_pixels = pixels;
		screenbuffer_pitch = (int32_t)pitch;
		screenbuffer_locked = true;
	}
}

static bool clean_output_enabled(void) {
	// When a pause/results menu overlay is active, CLEAN outputs fall back to
	// the full frame anyway, so a clean snapshot would be wasted work. Use the
	// frame-latched layout so a mode change cannot alter this mid-frame.
	if (!video_ready || !screenbuffer_locked || frame_overlay_active) {
		return false;
	}
	if (frame_tv_kind == OUTPUT_CLEAN && tv_available) {
		return true;
	}
	if (frame_pad_kind == OUTPUT_CLEAN && pad_available) {
		return true;
	}
	return false;
}

static void copy_locked_frame_to_packed(rgba_t *dst_pixels) {
	const uint8_t *src = (const uint8_t *)screenbuffer_pixels;
	const size_t row_bytes = (size_t)render_width * sizeof(rgba_t);
	uint8_t *dst = (uint8_t *)dst_pixels;
	for (int y = 0; y < render_height; y++) {
		memcpy(dst + (size_t)y * row_bytes, src + (size_t)y * (size_t)screenbuffer_pitch, row_bytes);
	}
}

void platform_capture_clean_frame(void) {
	// Only CLEAN TV / CLEAN PAD need a snapshot of the 3D pass. In particular
	// TV-only and performance mode must not pay for a full-frame copy that is
	// never presented.
	if (!clean_output_enabled()) {
		frame_has_clean = false;
		return;
	}

	copy_locked_frame_to_packed(clean_pixels);
	frame_has_clean = true;
}

void platform_set_overlay_active(bool active) {
	frame_overlay_active = active;
}

// Copy the active logical frame into a max-size streaming texture. We lock the
// whole texture (never a sub-rect: SDL's Wii U driver does not handle sub-rect
// locks/flushes reliably) and copy rows because the logical row pitch may be
// smaller than the full texture pitch.
static void upload_full_texture(SDL_Texture *texture, const void *src_pixels, int32_t src_pitch) {
	if (!texture || !src_pixels || render_width <= 0 || render_height <= 0) {
		return;
	}
	void *dst_pixels = NULL;
	int dst_pitch = 0;
	if (SDL_LockTexture(texture, NULL, &dst_pixels, &dst_pitch) != 0 || !dst_pixels || dst_pitch <= 0) {
		return;
	}

	const size_t row_bytes = (size_t)render_width * sizeof(rgba_t);
	const uint8_t *src = (const uint8_t *)src_pixels;
	uint8_t *dst = (uint8_t *)dst_pixels;
	if ((size_t)src_pitch == row_bytes && (size_t)dst_pitch == row_bytes) {
		memcpy(dst, src, row_bytes * (size_t)render_height);
	}
	else {
		for (int y = 0; y < render_height; y++) {
			memcpy(dst, src, row_bytes);
			src += src_pitch;
			dst += dst_pitch;
		}
	}
	DCFlushRange(dst_pixels, (uint32_t)dst_pitch * (uint32_t)render_height);
	SDL_UnlockTexture(texture);
}

static void present_target(wiiu_target_t *target, output_kind_t kind) {
	if (!target || !target->renderer || kind == OUTPUT_OFF) {
		return;
	}

	SDL_Texture *source = NULL;
	if (kind == OUTPUT_CLEAN) {
		source = target->clean_texture;
	}
	else if (kind == OUTPUT_FULL) {
		source = target->full_texture;
	}
	if (kind != OUTPUT_BLANK && !source) {
		return;
	}

	int out_width = 0;
	int out_height = 0;
	if (SDL_GetRendererOutputSize(target->renderer, &out_width, &out_height) != 0 || out_width <= 0 || out_height <= 0) {
		SDL_GetWindowSize(target->window, &out_width, &out_height);
	}

	// Preserve the 16:9 framebuffer aspect ratio and pillarbox/letterbox if
	// the output mode is not exactly 16:9.
	const float target_aspect = (float)render_width / (float)render_height;
	int dst_w = out_width;
	int dst_h = (int)((float)out_width / target_aspect + 0.5f);
	if (dst_h > out_height) {
		dst_h = out_height;
		dst_w = (int)((float)out_height * target_aspect + 0.5f);
	}

	SDL_Rect src = {
		.x = 0,
		.y = 0,
		.w = render_width,
		.h = render_height,
	};
	SDL_Rect dst = {
		.x = (out_width - dst_w) / 2,
		.y = (out_height - dst_h) / 2,
		.w = dst_w,
		.h = dst_h,
	};

	SDL_SetRenderDrawColor(target->renderer, 0, 0, 0, 255);
	SDL_RenderClear(target->renderer);
	if (kind != OUTPUT_BLANK && source) {
		SDL_RenderCopy(target->renderer, source, &src, &dst);
	}
	SDL_RenderPresent(target->renderer);
}

static void platform_end_frame(void) {
	if (!video_ready || !frame_primary_target) {
		return;
	}

	wiiu_target_t *primary = frame_primary_target;
	output_kind_t tv_kind, pad_kind;
	get_frame_output_kinds(&tv_kind, &pad_kind);

	wiiu_target_t *secondary = NULL;
	output_kind_t secondary_kind = OUTPUT_OFF;
	if (primary != &tv_target && tv_kind != OUTPUT_OFF) {
		secondary = &tv_target;
		secondary_kind = tv_kind;
	}
	else if (primary != &pad_target && pad_kind != OUTPUT_OFF) {
		secondary = &pad_target;
		secondary_kind = pad_kind;
	}

	if (screenbuffer_locked) {
		// Make CPU writes visible to the GX2 texture fetch before presenting.
		DCFlushRange(screenbuffer_pixels, (uint32_t)screenbuffer_pitch * (uint32_t)render_height);

		if (screenshot_requested) {
			screenshot_requested = false;
			save_screenshot_bmp(screenbuffer_pixels, screenbuffer_pitch);
		}

		// Feed a second FULL output directly from the locked primary buffer
		// before unlocking it.
		if (secondary && secondary_kind == OUTPUT_FULL && secondary->full_texture) {
			upload_full_texture(secondary->full_texture, screenbuffer_pixels, screenbuffer_pitch);
		}

		SDL_UnlockTexture(primary->full_texture);
		screenbuffer_locked = false;
	}
	else {
		const int row_pitch = render_width * (int)sizeof(rgba_t);
		if (screenshot_requested) {
			screenshot_requested = false;
			save_screenshot_bmp(fallback_pixels, row_pitch);
		}
		upload_full_texture(primary->full_texture, fallback_pixels, row_pitch);
		if (secondary && secondary_kind == OUTPUT_FULL && secondary->full_texture) {
			upload_full_texture(secondary->full_texture, fallback_pixels, row_pitch);
		}
	}

	if (secondary && secondary_kind == OUTPUT_CLEAN && secondary->clean_texture) {
		upload_full_texture(secondary->clean_texture, clean_pixels, render_width * (int32_t)sizeof(rgba_t));
	}

	const bool tv_active = tv_kind != OUTPUT_OFF && tv_available;
	const bool pad_active = pad_kind != OUTPUT_OFF && pad_available;
	const bool reassert = output_reassert_pending;

	// Enable newly active outputs before their first present.
	outputs_enable_before_present(tv_active, pad_active, reassert);

	// Exactly one GX2SwapScanBuffers() per frame. The TV window is the swap
	// driver whenever it exists: in GAMEPAD ONLY mode it presents a blank
	// frame to the disabled TV output after the GamePad target was copied.
	if (pad_available && pad_active) {
		present_target(&pad_target, pad_kind);
	}
	if (tv_available) {
		if (tv_active) {
			present_target(&tv_target, tv_kind);
		}
		else {
			present_target(&tv_target, OUTPUT_BLANK);
		}
	}

	// Disable outputs that are no longer used, and re-assert after SDL's first
	// present / HOME return. Nothing here runs when the layout is unchanged.
	outputs_apply_after_present(tv_active, pad_active, reassert);

	if (perf_freq > 0 && auto_res_frame_start > 0) {
		uint64_t now = SDL_GetPerformanceCounter();
		if (now > auto_res_frame_start) {
			double frame_seconds = (double)(now - auto_res_frame_start) / (double)perf_freq;
			update_auto_resolution(frame_seconds);
		}
	}
}

rgba_t *platform_get_screenbuffer(int32_t *pitch) {
	*pitch = screenbuffer_pitch;
	return (rgba_t *)screenbuffer_pixels;
}


// -----------------------------------------------------------------------------
// Input
//
// GamePad is read directly through VPAD so buttons and motion come from the
// same sample queue. Opening the GamePad as an SDL joystick as well would make
// SDL and this backend compete for VPAD samples, so the GamePad device is
// skipped in refresh_joysticks(); Pro/Classic controllers stay on SDL.
//
// Raw SDL button indices for WPAD controllers:
//   0 A, 1 B, 2 X, 3 Y, 6 L, 7 R, 8 ZL, 9 ZR, 10 Plus, 11 Minus,
//   12 DLeft, 13 DUp, 14 DRight, 15 DDown.
// Axis 0 = left X (+ right), axis 1 = left Y (+ down).

static void release_all_buttons(void) {
	for (int b = 0; b < INPUT_BUTTON_MAX; b++) {
		input_set_button_state((button_t)b, 0.0f);
	}
}

static void close_joysticks(void) {
	for (int i = 0; i < joysticks_len; i++) {
		if (joysticks[i]) {
			SDL_JoystickClose(joysticks[i]);
			joysticks[i] = NULL;
		}
	}
	joysticks_len = 0;
}

static bool is_gamepad_joystick_name(const char *name) {
	if (!name) {
		return false;
	}
	return strstr(name, "Gamepad") != NULL || strstr(name, "GamePad") != NULL ||
		strstr(name, "GAMEPAD") != NULL;
}

static void refresh_joysticks(void) {
	close_joysticks();
	joysticks_dirty = false;
	release_all_buttons();

	int count = SDL_NumJoysticks();
	for (int i = 0; i < count && joysticks_len < WIIU_MAX_JOYSTICKS; i++) {
		const char *name = SDL_JoystickNameForIndex(i);
		if (is_gamepad_joystick_name(name)) {
			OSReport("wipeout: joystick %d '%s' handled by direct VPAD input\n", i, name);
			continue;
		}
		SDL_Joystick *js = SDL_JoystickOpen(i);
		if (!js) {
			continue;
		}
		joysticks[joysticks_len++] = js;
		OSReport("wipeout: joystick %d '%s' (%d buttons, %d axes)\n",
			i, SDL_JoystickName(js), SDL_JoystickNumButtons(js), SDL_JoystickNumAxes(js));
	}
	if (joysticks_len == 0) {
		OSReport("wipeout: no SDL joysticks (GamePad uses VPAD)\n");
	}
}

static float axis_with_deadzone(int value) {
	float v = (float)value / 32767.0f;
	float a = fabsf(v);
	if (a <= WIIU_STICK_DEADZONE) {
		return 0.0f;
	}
	float scaled = (a - WIIU_STICK_DEADZONE) / (1.0f - WIIU_STICK_DEADZONE);
	if (scaled > 1.0f) {
		scaled = 1.0f;
	}
	return (v < 0.0f) ? -scaled : scaled;
}

static float float_axis_with_deadzone(float v) {
	float a = fabsf(v);
	if (a <= WIIU_STICK_DEADZONE) {
		return 0.0f;
	}
	float scaled = (a - WIIU_STICK_DEADZONE) / (1.0f - WIIU_STICK_DEADZONE);
	if (scaled > 1.0f) {
		scaled = 1.0f;
	}
	return (v < 0.0f) ? -scaled : scaled;
}

static float gyro_max_angle_degrees(void) {
	// Menu values 1..5; higher number = more sensitive = smaller full-lock angle.
	static const float angles[WIIU_GYRO_SENSITIVITY_COUNT] = {45.0f, 38.0f, 31.0f, 25.0f, 20.0f};
	int sensitivity = wiiu_settings.gyro_sensitivity;
	if (sensitivity < 0 || sensitivity >= WIIU_GYRO_SENSITIVITY_COUNT) {
		sensitivity = 2;
	}
	return angles[sensitivity];
}

void platform_gyro_recenter(void) {
	gyro_recenter_pending = true;
	gyro_steering = 0.0f;
}

bool platform_gyro_available(void) {
	return vpad_has_state && vpad_has_angle;
}

float platform_gyro_steering(void) {
	if (!gyro_race_active || wiiu_settings.gyro_mode == WIIU_GYRO_OFF || !platform_gyro_available()) {
		return 0.0f;
	}
	return gyro_steering;
}

void platform_set_gyro_race_active(bool active) {
	if (!active) {
		gyro_steering = 0.0f;
	}
	if (active && !gyro_race_active) {
		gyro_recenter_pending = true;
	}
	gyro_race_active = active;
}

// -----------------------------------------------------------------------------
// GamePad rumble
//
// VPADControlMotor plays a one-shot pattern of up to 120 bits at 120 Hz (the
// pattern is not looped). Strength selects the duty cycle of the 15-byte
// pattern; platform_rumble_stop() cancels anything still playing.

static void rumble_tick(void) {
	if (rumble_active && platform_now() >= rumble_until) {
		platform_rumble_stop();
	}
}

void platform_rumble_stop(void) {
	if (rumble_active) {
		VPADStopMotor(VPAD_CHAN_0);
	}
	rumble_active = false;
	rumble_strength = 0.0f;
	rumble_until = 0.0;
}

void platform_rumble(float strength, float duration) {
	if (!wiiu_settings.vibration || in_background || !vpad_has_state) {
		return;
	}
	if (strength <= 0.0f || duration <= 0.0f) {
		return;
	}

	strength = fminf(strength, 1.0f);
	if (duration > WIIU_RUMBLE_MAX_SEC) {
		duration = WIIU_RUMBLE_MAX_SEC;
	}

	double now = platform_now();
	if (rumble_active && now < rumble_until) {
		// Do not cut a stronger pulse short with a weaker event.
		if (rumble_strength > strength + 0.05f && rumble_until - now > 0.03) {
			return;
		}
	}

	int bits = (int)(duration * (float)WIIU_RUMBLE_BITS_HZ + 0.5f);
	if (bits < 1) {
		bits = 1;
	}
	if (bits > WIIU_RUMBLE_BYTES * 8) {
		bits = WIIU_RUMBLE_BYTES * 8;
	}

	// Duty cycle: light ~25%, medium ~50%, strong 100%.
	uint8_t fill = strength < 0.35f ? 0x11 : (strength < 0.70f ? 0x33 : 0xFF);
	memset(rumble_pattern, fill, sizeof(rumble_pattern));

	if (VPADControlMotor(VPAD_CHAN_0, rumble_pattern, (uint8_t)bits) >= 0) {
		rumble_active = true;
		rumble_strength = strength;
		rumble_until = now + duration;
	}
}

static void update_gyro_steering(void) {
	double now = platform_now();
	float dt = (float)(now - gyro_last_poll);
	gyro_last_poll = now;
	if (dt <= 0.0f || dt > 0.10f) {
		dt = 1.0f / 60.0f;
	}

	if (!gyro_race_active || wiiu_settings.gyro_mode == WIIU_GYRO_OFF || !platform_gyro_available()) {
		gyro_steering = 0.0f;
		return;
	}

	if (gyro_recenter_pending) {
		gyro_neutral = vpad_latest.angle.z;
		gyro_steering = 0.0f;
		gyro_recenter_pending = false;
		return;
	}

	float delta_rad = (vpad_latest.angle.z - gyro_neutral) * (2.0f * (float)M_PI);
	while (delta_rad > (float)M_PI) {
		delta_rad -= 2.0f * (float)M_PI;
	}
	while (delta_rad < -(float)M_PI) {
		delta_rad += 2.0f * (float)M_PI;
	}

	float delta_deg = delta_rad * (180.0f / (float)M_PI);
	if (wiiu_settings.gyro_invert) {
		delta_deg = -delta_deg;
	}

	// Positive gyro roll means "left" in game steering space.
	float target = 0.0f;
	if (fabsf(delta_deg) > WIIU_GYRO_DEADZONE_DEG) {
		float magnitude = (fabsf(delta_deg) - WIIU_GYRO_DEADZONE_DEG) /
			(gyro_max_angle_degrees() - WIIU_GYRO_DEADZONE_DEG);
		magnitude = clamp(magnitude, 0.0f, 1.0f);
		target = delta_deg > 0.0f ? magnitude : -magnitude;
	}

	float follow = 1.0f - expf(-dt * 22.0f);
	gyro_steering += (target - gyro_steering) * follow;
	if (fabsf(gyro_steering) < 0.002f) {
		gyro_steering = 0.0f;
	}
}

static void poll_vpad(void) {
	VPADStatus samples[WIIU_VPAD_SAMPLES];
	VPADReadError err = VPAD_READ_SUCCESS;
	int32_t read = VPADRead(VPAD_CHAN_0, samples, WIIU_VPAD_SAMPLES, &err);

	if (read > 0 && (err == VPAD_READ_SUCCESS || err == VPAD_READ_NO_SAMPLES)) {
		// VPADRead returns samples sorted newest to oldest.
		vpad_latest = samples[0];
		vpad_has_state = true;
		vpad_has_angle = true;
	}
	else if (err == VPAD_READ_INVALID_CONTROLLER) {
		vpad_has_state = false;
		vpad_has_angle = false;
		platform_rumble_stop();
	}

	update_gyro_steering();
}

static void poll_joysticks(void) {
	if (in_background) {
		return;
	}

	poll_vpad();
	SDL_JoystickUpdate();

	float btn_a = 0.0f, btn_b = 0.0f, btn_x = 0.0f, btn_y = 0.0f;
	float btn_l = 0.0f, btn_r = 0.0f, btn_zl = 0.0f, btn_zr = 0.0f;
	float btn_plus = 0.0f, btn_minus = 0.0f;
	float dpad_l = 0.0f, dpad_r = 0.0f, dpad_u = 0.0f, dpad_d = 0.0f;
	float stick_l = 0.0f, stick_r = 0.0f, stick_u = 0.0f, stick_d = 0.0f;
	float touch_a = 0.0f, touch_b = 0.0f;
	float touch_l = 0.0f, touch_r = 0.0f, touch_u = 0.0f, touch_d = 0.0f;

	if (vpad_has_state) {
		const uint32_t hold = vpad_latest.hold;
		btn_a     = (hold & VPAD_BUTTON_A)     ? 1.0f : 0.0f;
		btn_b     = (hold & VPAD_BUTTON_B)     ? 1.0f : 0.0f;
		btn_x     = (hold & VPAD_BUTTON_X)     ? 1.0f : 0.0f;
		btn_y     = (hold & VPAD_BUTTON_Y)     ? 1.0f : 0.0f;
		btn_l     = (hold & VPAD_BUTTON_L)     ? 1.0f : 0.0f;
		btn_r     = (hold & VPAD_BUTTON_R)     ? 1.0f : 0.0f;
		btn_zl    = (hold & VPAD_BUTTON_ZL)    ? 1.0f : 0.0f;
		btn_zr    = (hold & VPAD_BUTTON_ZR)    ? 1.0f : 0.0f;
		btn_plus  = (hold & VPAD_BUTTON_PLUS)  ? 1.0f : 0.0f;
		btn_minus = (hold & VPAD_BUTTON_MINUS) ? 1.0f : 0.0f;
		dpad_l    = (hold & VPAD_BUTTON_LEFT)  ? 1.0f : 0.0f;
		dpad_u    = (hold & VPAD_BUTTON_UP)    ? 1.0f : 0.0f;
		dpad_r    = (hold & VPAD_BUTTON_RIGHT) ? 1.0f : 0.0f;
		dpad_d    = (hold & VPAD_BUTTON_DOWN)  ? 1.0f : 0.0f;

		float lx = float_axis_with_deadzone(vpad_latest.leftStick.x);
		// VPAD stick Y is positive when pushed up.
		float ly = float_axis_with_deadzone(vpad_latest.leftStick.y);

		if (lx < 0.0f) stick_l = fmaxf(stick_l, -lx);
		else if (lx > 0.0f) stick_r = fmaxf(stick_r, lx);
		if (ly > 0.0f) stick_u = fmaxf(stick_u, ly);
		else if (ly < 0.0f) stick_d = fmaxf(stick_d, -ly);

		if (hold & VPAD_BUTTON_STICK_L) {
			// L3 click recenters the gyro for race steering.
			if (!vpad_l3_was_down) {
				platform_gyro_recenter();
			}
			vpad_l3_was_down = true;
		}
		else {
			vpad_l3_was_down = false;
		}
	}

	// Touchscreen gestures for menus (and the title screen): swipe to move,
	// tap to confirm/select, long-press to go back. Disabled while actively
	// piloting so it can never interfere with a race.
	if (wiiu_settings.touch_controls && !gyro_race_active && vpad_has_state) {
		const VPADTouchData *touch = &vpad_latest.tpNormal;
		const bool down = touch->touched != 0;
		const double now = platform_now();
		if (down) {
			const uint16_t tx = touch->x;
			const uint16_t ty = touch->y;
			if (!touch_was_down) {
				touch_was_down = true;
				touch_gesture_consumed = false;
				touch_start_x = tx;
				touch_start_y = ty;
				touch_start_time = now;
			}
			else if (!touch_gesture_consumed) {
				const int dx = (int)tx - (int)touch_start_x;
				const int dy = (int)ty - (int)touch_start_y;
				const int adx = dx < 0 ? -dx : dx;
				const int ady = dy < 0 ? -dy : dy;
				if (adx > ady && adx > 70) {
					if (dx < 0) touch_l = 1.0f; else touch_r = 1.0f;
					touch_gesture_consumed = true;
				}
				else if (ady > adx && ady > 55) {
					if (dy < 0) touch_u = 1.0f; else touch_d = 1.0f;
					touch_gesture_consumed = true;
				}
				else if (now - touch_start_time > 0.55) {
					touch_b = 1.0f;
					touch_gesture_consumed = true;
				}
			}
		}
		else if (touch_was_down) {
			touch_was_down = false;
			if (!touch_gesture_consumed && now - touch_start_time < 0.45) {
				touch_a = 1.0f;
			}
			touch_gesture_consumed = false;
		}
	}
	else {
		touch_was_down = false;
		touch_gesture_consumed = false;
	}

	for (int j = 0; j < joysticks_len; j++) {
		SDL_Joystick *js = joysticks[j];
		if (!js) {
			continue;
		}

		const int nbuttons = SDL_JoystickNumButtons(js);
		const int naxes = SDL_JoystickNumAxes(js);

		#define RAW_BTN(index) ((index) < nbuttons ? (float)SDL_JoystickGetButton(js, (index)) : 0.0f)
		btn_a     = fmaxf(btn_a,     RAW_BTN(0));
		btn_b     = fmaxf(btn_b,     RAW_BTN(1));
		btn_x     = fmaxf(btn_x,     RAW_BTN(2));
		btn_y     = fmaxf(btn_y,     RAW_BTN(3));
		btn_l     = fmaxf(btn_l,     RAW_BTN(6));
		btn_r     = fmaxf(btn_r,     RAW_BTN(7));
		btn_zl    = fmaxf(btn_zl,    RAW_BTN(8));
		btn_zr    = fmaxf(btn_zr,    RAW_BTN(9));
		btn_plus  = fmaxf(btn_plus,  RAW_BTN(10));
		btn_minus = fmaxf(btn_minus, RAW_BTN(11));
		dpad_l    = fmaxf(dpad_l,    RAW_BTN(12));
		dpad_u    = fmaxf(dpad_u,    RAW_BTN(13));
		dpad_r    = fmaxf(dpad_r,    RAW_BTN(14));
		dpad_d    = fmaxf(dpad_d,    RAW_BTN(15));
		#undef RAW_BTN

		float lx = (naxes > 0) ? axis_with_deadzone(SDL_JoystickGetAxis(js, 0)) : 0.0f;
		float ly = (naxes > 1) ? axis_with_deadzone(SDL_JoystickGetAxis(js, 1)) : 0.0f;

		// SDL axis 1 is negative when the stick is pushed up.
		if (lx < 0.0f) {
			stick_l = fmaxf(stick_l, -lx);
		}
		else if (lx > 0.0f) {
			stick_r = fmaxf(stick_r, lx);
		}
		if (ly < 0.0f) {
			stick_u = fmaxf(stick_u, -ly);
		}
		else if (ly > 0.0f) {
			stick_d = fmaxf(stick_d, ly);
		}
	}

	// Steering: expose the analog stick through the D-pad steering bindings as
	// well, so the default control configuration gains analog steering without
	// requiring a save file. Menu navigation uses both D-pad and stick.
	float steer_l = fmaxf(dpad_l, fmaxf(stick_l, touch_l));
	float steer_r = fmaxf(dpad_r, fmaxf(stick_r, touch_r));
	float nav_u = fmaxf(dpad_u, fmaxf(stick_u, touch_u));
	float nav_d = fmaxf(dpad_d, fmaxf(stick_d, touch_d));

	input_set_button_state(INPUT_GAMEPAD_DPAD_LEFT, steer_l);
	input_set_button_state(INPUT_GAMEPAD_DPAD_RIGHT, steer_r);
	input_set_button_state(INPUT_GAMEPAD_DPAD_UP, nav_u);
	input_set_button_state(INPUT_GAMEPAD_DPAD_DOWN, nav_d);
	input_set_button_state(INPUT_GAMEPAD_L_STICK_LEFT, stick_l);
	input_set_button_state(INPUT_GAMEPAD_L_STICK_RIGHT, stick_r);
	input_set_button_state(INPUT_GAMEPAD_L_STICK_UP, stick_u);
	input_set_button_state(INPUT_GAMEPAD_L_STICK_DOWN, stick_d);

	// A and ZR both thrust; A also confirms menus. Touch taps emit A.
	input_set_button_state(INPUT_GAMEPAD_A, fmaxf(btn_a, fmaxf(btn_zr, touch_a)));
	input_set_button_state(INPUT_GAMEPAD_R_TRIGGER, btn_zr);

	// B is menu back and also fires weapons. X keeps its native fire binding.
	input_set_button_state(INPUT_GAMEPAD_B, fmaxf(btn_b, touch_b));
	input_set_button_state(INPUT_GAMEPAD_X, fmaxf(btn_x, btn_b));

	// ZL and L are left airbrake; R is right airbrake.
	input_set_button_state(INPUT_GAMEPAD_L_SHOULDER, fmaxf(btn_l, btn_zl));
	input_set_button_state(INPUT_GAMEPAD_L_TRIGGER, btn_zl);
	input_set_button_state(INPUT_GAMEPAD_R_SHOULDER, btn_r);

	// Plus pauses / confirms. Minus changes the camera and acts as menu back.
	input_set_button_state(INPUT_GAMEPAD_START, btn_plus);
	input_set_button_state(INPUT_GAMEPAD_SELECT, btn_minus);
	input_set_button_state(INPUT_GAMEPAD_Y, fmaxf(btn_y, btn_minus));
}

static void platform_pump_events(void) {
	SDL_Event ev;
	while (SDL_PollEvent(&ev)) {
		switch (ev.type) {
			case SDL_QUIT:
				wants_to_exit = true;
				break;

			case SDL_APP_WILLENTERBACKGROUND:
				in_background = true;
				release_all_buttons();
				gyro_race_active = false;
				gyro_steering = 0.0f;
				platform_rumble_stop();
				if (audio_device != 0) {
					SDL_PauseAudioDevice(audio_device, 1);
				}
				// No rendering or audio is running now, so waiting for the writer
				// here cannot cause a visible hitch or an audio dropout.
				settings_flush_blocking();
				break;

			case SDL_APP_DIDENTERFOREGROUND:
				in_background = false;
				vpad_has_state = false;
				gyro_recenter_pending = true;
				gyro_last_poll = platform_now();
				output_reassert_pending = true;
				if (audio_device != 0 && audio_callback) {
					SDL_PauseAudioDevice(audio_device, 0);
				}
				break;

			case SDL_JOYDEVICEADDED:
			case SDL_JOYDEVICEREMOVED:
				joysticks_dirty = true;
				break;

			default:
				break;
		}
	}

	if (joysticks_dirty) {
		refresh_joysticks();
	}

	if (!in_background) {
		poll_joysticks();
	}
}


// -----------------------------------------------------------------------------
// Entry point

int main(int argc, char *argv[]) {
	(void)argc;
	(void)argv;

	setvbuf(stdout, NULL, _IONBF, 0);
	OSReport("wipeout: main start\n");
	printf("WIIUpout Wii U starting\n");

	perf_freq = SDL_GetPerformanceFrequency();
	settings_set_defaults();
	gyro_last_poll = platform_now();
	storage_mutex = SDL_CreateMutex();

	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) != 0) {
		OSReport("wipeout: SDL_Init video failed: %s\n", SDL_GetError());
		printf("SDL_Init(video/joystick) failed: %s\n", SDL_GetError());
		return 1;
	}
	OSReport("wipeout: SDL_Init video ok\n");

	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
		OSReport("wipeout: SDL_Init audio failed: %s\n", SDL_GetError());
		printf("SDL_Init(audio) failed: %s (continuing without sound)\n", SDL_GetError());
	}
	else {
		OSReport("wipeout: SDL_Init audio ok\n");
	}

	ensure_save_directory();
	OSReport("wipeout: save dir ok\n");
	wiiu_settings_load();
	settings_start_async();
	OSReport("wipeout: settings loaded\n");

	SDL_JoystickEventState(SDL_ENABLE);
	refresh_joysticks();
	OSReport("wipeout: joysticks ok\n");

	platform_video_init();
	if (!video_ready) {
		OSReport("wipeout: video init failed\n");
		printf("Fatal: video initialization failed\n");
		SDL_Quit();
		return 1;
	}
	OSReport("wipeout: video init ok\n");

	platform_audio_init();
	OSReport("wipeout: audio init done\n");

	system_init();
	OSReport("wipeout: system_init done\n");

	while (!wants_to_exit) {
		platform_pump_events();
		if (wants_to_exit) {
			break;
		}

		if (in_background) {
			// ProcUI is handled inside SDL_PumpEvents(); keep pumping until we
			// either return to the foreground or are asked to exit.
			SDL_Delay(16);
			continue;
		}

		platform_prepare_frame();
		system_update();
		platform_end_frame();
	}

	settings_flush_blocking();
	settings_stop_async();
	system_cleanup();
	platform_rumble_stop();
	platform_audio_cleanup();
	close_joysticks();
	platform_video_cleanup();

	// SDL_Quit() shuts down ProcUI. On an in-game quit it asks Cafe OS to
	// return to the home menu; on a ProcUI-initiated exit it finishes cleanly.
	SDL_Quit();
	return 0;
}
