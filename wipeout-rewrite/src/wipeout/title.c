#include "../system.h"
#include "../input.h"
#include "../utils.h"
#include "../render.h"
#include "../mem.h"
#ifdef __WIIU__
#include "../platform.h"
#endif

#include "title.h"
#include "ui.h"
#include "image.h"
#include "game.h"
#include "i18n.h"

static uint16_t title_image;
static float start_time;
static bool has_shown_attract = false;

#ifdef __WIIU__
#define WIIU_TITLE_WIDTH  800
#define WIIU_TITLE_HEIGHT 450
#define WIIU_TITLE_ASSET  "wipeout/wiiupout/wiptitle.rgba"

static bool title_load_custom(void) {
	if (!platform_asset_exists(WIIU_TITLE_ASSET)) {
		return false;
	}
	uint32_t bytes_read = 0;
	uint8_t *bytes = platform_load_asset(WIIU_TITLE_ASSET, &bytes_read);
	if (!bytes) {
		return false;
	}
	bool ok = bytes_read == WIIU_TITLE_WIDTH * WIIU_TITLE_HEIGHT * (uint32_t)sizeof(rgba_t);
	if (ok) {
		title_image = render_texture_create(
			WIIU_TITLE_WIDTH, WIIU_TITLE_HEIGHT, (rgba_t *)bytes
		);
	}
	mem_temp_free(bytes);
	return ok;
}
#endif

void title_init(void) {
#ifdef __WIIU__
	if (!title_load_custom()) {
		title_image = image_get_texture("wipeout/textures/wiptitle.tim");
	}
#else
	title_image = image_get_texture("wipeout/textures/wiptitle.tim");
#endif
	start_time = system_time();
	sfx_music_mode(SFX_MUSIC_RANDOM);
}

void title_update(void) {
	render_set_view_2d();
	render_push_2d(vec2i(0, 0), render_size(), rgba(128, 128, 128, 255), title_image);
	ui_draw_text_centered(i18n(STR_PRESS_ENTER), ui_scaled_pos(UI_POS_BOTTOM | UI_POS_CENTER, vec2i(0, -47)), UI_SIZE_8, UI_COLOR_DEFAULT);


	if (input_pressed(A_MENU_SELECT) || input_pressed(A_MENU_START)) {
		sfx_play(SFX_MENU_SELECT);
		game_set_scene(GAME_SCENE_MAIN_MENU);
	}

	float duration = system_time() - start_time;
	if (
		(has_shown_attract && duration > 5) ||
		(duration > 10)
	) {
		sfx_music_mode(SFX_MUSIC_RANDOM);
		has_shown_attract = true;
		g.is_attract_mode = true;
		g.pilot = rand_int(0, len(def.pilots));
		do {
			g.circuit = rand_int(0, NUM_CIRCUITS);
		} while (!g.installed_circuits[g.circuit] || def.circuits[g.circuit].is_bonus_circuit);

		g.race_class = rand_int(0, NUM_RACE_CLASSES);
		g.race_type = RACE_TYPE_SINGLE;
		game_set_scene(GAME_SCENE_RACE);
	}
}
