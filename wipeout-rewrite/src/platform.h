#ifndef PLATFORM_H
#define PLATFORM_H

#include "types.h"

void platform_exit(void);
vec2i_t platform_screen_size(void);
double platform_now(void);
bool platform_get_fullscreen(void);
void platform_set_fullscreen(bool fullscreen);
void platform_set_audio_mix_cb(void (*cb)(float *buffer, uint32_t len));
// Serialize main-thread access to audio-shared buffers. Must not be called from
// the audio callback itself.
void platform_audio_lock(void);
void platform_audio_unlock(void);

bool platform_asset_exists(const char *name);
FILE *platform_open_asset(const char *name, const char *mode);
uint8_t *platform_load_asset(const char *name, uint32_t *bytes_read);
uint8_t *platform_load_userdata(const char *name, uint32_t *bytes_read);
uint32_t platform_store_userdata(const char *name, void *bytes, int32_t len);

#if defined(RENDERER_SOFTWARE)
	rgba_t *platform_get_screenbuffer(int32_t *pitch);
#endif

#ifdef __WIIU__
// Copies the current software framebuffer into the clean ("no HUD") buffer.
void platform_capture_clean_frame(void);
// Gameplay menus are temporarily mirrored on CLEAN outputs.
void platform_set_overlay_active(bool active);
// Gyro steering is only applied while the active race is being controlled.
void platform_set_gyro_race_active(bool active);
void platform_gyro_recenter(void);
bool platform_gyro_available(void);
float platform_gyro_steering(void);
// Short GamePad rumble pulse (strength 0..1, duration in seconds).
void platform_rumble(float strength, float duration);
void platform_rumble_stop(void);
// Queues a BMP screenshot of the next completed frame on the SD card.
void platform_request_screenshot(void);
#endif

#endif
