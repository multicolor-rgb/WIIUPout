#include <math.h>

#include "../render.h"
#include "../utils.h"
#include "../mem.h"

#include "ui.h"
#include "image.h"
#include "font_pl.h"

// HUD and menus are laid out in the original 400x225 logical space. The
// framebuffer resolution can be changed at runtime; scaling the layout with
// it keeps UI proportions and legibility identical on every resolution.
#define UI_BASE_WIDTH  400.0f
#define UI_BASE_HEIGHT 225.0f

typedef struct {
	vec2i_t offset;
	uint16_t width;
} glyph_t;

typedef struct {
	uint16_t texture;
	uint16_t height;
	glyph_t glyphs[40];
} char_set_t;

int ui_scale = 2;

char_set_t char_set[UI_SIZE_MAX] = {
	[UI_SIZE_16] = {
		.texture = 0,
		.height = 16,
		.glyphs = {
			{{  0,   0}, 25}, {{ 25,   0}, 24}, {{ 49,   0}, 17}, {{ 66,   0}, 24}, {{ 90,   0}, 24}, {{114,   0}, 17}, {{131,   0}, 25}, {{156,   0}, 18},
			{{174,   0},  7}, {{181,   0}, 17}, {{  0,  16}, 17}, {{ 17,  16}, 17}, {{ 34,  16}, 28}, {{ 62,  16}, 17}, {{ 79,  16}, 24}, {{103,  16}, 24},
			{{127,  16}, 26}, {{153,  16}, 24}, {{177,  16}, 18}, {{195,  16}, 17}, {{  0,  32}, 17}, {{ 17,  32}, 17}, {{ 34,  32}, 29}, {{ 63,  32}, 24},
			{{ 87,  32}, 17}, {{104,  32}, 18}, {{122,  32}, 24}, {{146,  32}, 10}, {{156,  32}, 18}, {{174,  32}, 17}, {{191,  32}, 18}, {{  0,  48}, 18},
			{{ 18,  48}, 18}, {{ 36,  48}, 18}, {{ 54,  48}, 22}, {{ 76,  48}, 25}, {{101,  48},  7}, {{108,  48},  7}, {{198,   0},  0}, {{198,   0},  0}
		}
	},
	[UI_SIZE_12] = {
		.texture = 0,
		.height = 12,
		.glyphs = {
			{{  0,   0}, 19}, {{ 19,   0}, 19}, {{ 38,   0}, 14}, {{ 52,   0}, 19}, {{ 71,   0}, 19}, {{ 90,   0}, 13}, {{103,   0}, 19}, {{122,   0}, 14},
			{{136,   0},  6}, {{142,   0}, 13}, {{155,   0}, 14}, {{169,   0}, 14}, {{  0,  12}, 22}, {{ 22,  12}, 14}, {{ 36,  12}, 19}, {{ 55,  12}, 18},
			{{ 73,  12}, 20}, {{ 93,  12}, 19}, {{112,  12}, 15}, {{127,  12}, 14}, {{141,  12}, 13}, {{154,  12}, 13}, {{167,  12}, 22}, {{  0,  24}, 19},
			{{ 19,  24}, 13}, {{ 32,  24}, 14}, {{ 46,  24}, 19}, {{ 65,  24},  8}, {{ 73,  24}, 15}, {{ 88,  24}, 13}, {{101,  24}, 14}, {{115,  24}, 15},
			{{130,  24}, 14}, {{144,  24}, 15}, {{159,  24}, 18}, {{177,  24}, 19}, {{196,  24},  5}, {{201,  24},  5}, {{183,   0},  0}, {{183,   0},  0}
		}
	},
	[UI_SIZE_8] = {
		.texture = 0,
		.height = 8,
		.glyphs = {
			{{  0,   0}, 13}, {{ 13,   0}, 13}, {{ 26,   0}, 10}, {{ 36,   0}, 13}, {{ 49,   0}, 13}, {{ 62,   0},  9}, {{ 71,   0}, 13}, {{ 84,   0}, 10},
			{{ 94,   0},  4}, {{ 98,   0},  9}, {{107,   0}, 10}, {{117,   0}, 10}, {{127,   0}, 16}, {{143,   0}, 10}, {{153,   0}, 13}, {{166,   0}, 13},
			{{179,   0}, 14}, {{  0,   8}, 13}, {{ 13,   8}, 10}, {{ 23,   8},  9}, {{ 32,   8},  9}, {{ 41,   8},  9}, {{ 50,   8}, 16}, {{ 66,   8}, 14},
			{{ 80,   8},  9}, {{ 89,   8}, 10}, {{ 99,   8}, 13}, {{112,   8},  6}, {{118,   8}, 11}, {{129,   8}, 10}, {{139,   8}, 10}, {{149,   8}, 11},
			{{160,   8}, 10}, {{170,   8}, 10}, {{180,   8}, 12}, {{192,   8}, 14}, {{206,   8},  4}, {{210,   8},  4}, {{193,   0},  0}, {{193,   0},  0}
		}
	},
};

uint16_t icon_textures[UI_ICON_MAX];
static uint16_t pl_font_texture;

static void ui_load_pl_font(void) {
	uint32_t count = UI_PL_ATLAS_WIDTH * UI_PL_ATLAS_HEIGHT;
	rgba_t *pixels = mem_temp_alloc(count * sizeof(rgba_t));
	for (uint32_t i = 0; i < count; i++) {
		pixels[i] = ui_pl_atlas_palette[ui_pl_atlas_indices[i]];
	}
	pl_font_texture = render_texture_create(UI_PL_ATLAS_WIDTH, UI_PL_ATLAS_HEIGHT, pixels);
	mem_temp_free(pixels);
}

void ui_load(void) {
	texture_list_t tl = image_get_compressed_textures("wipeout/textures/drfonts.cmp");
	char_set[UI_SIZE_16].texture   = texture_from_list(tl, 0);
	char_set[UI_SIZE_12].texture   = texture_from_list(tl, 1);
	char_set[UI_SIZE_8 ].texture   = texture_from_list(tl, 2);
	icon_textures[UI_ICON_HAND]    = texture_from_list(tl, 3);
	icon_textures[UI_ICON_CONFIRM] = texture_from_list(tl, 5);
	icon_textures[UI_ICON_CANCEL]  = texture_from_list(tl, 6);
	icon_textures[UI_ICON_END]     = texture_from_list(tl, 7);
	icon_textures[UI_ICON_DEL]     = texture_from_list(tl, 8);
	icon_textures[UI_ICON_STAR]    = texture_from_list(tl, 9);
	ui_load_pl_font();
}

static float ui_effective_scale(void) {
	vec2i_t size = render_size();
	float layout = (float)size.x / UI_BASE_WIDTH;
	if (layout <= 0.0f) {
		layout = 1.0f;
	}
	int user_scale = ui_scale > 0 ? ui_scale : 1;
	return layout * (float)user_scale;
}

float ui_get_scale(void) {
	return ui_effective_scale();
}

void ui_set_scale(int scale) {
	ui_scale = max(1, scale);
}


vec2i_t ui_scaled(vec2i_t v) {
	float scale = ui_effective_scale();
	return vec2i((int)lroundf((float)v.x * scale), (int)lroundf((float)v.y * scale));
}

vec2i_t ui_scaled_screen(void) {
	return render_size();
}

vec2i_t ui_scaled_pos(ui_pos_t anchor, vec2i_t offset) {
	vec2i_t pos;
	vec2i_t screen_size = render_size();
	float scale = ui_effective_scale();

	if (flags_is(anchor, UI_POS_LEFT)) {
		pos.x = (int)lroundf((float)offset.x * scale);
	}
	else if (flags_is(anchor, UI_POS_CENTER)) {
		pos.x = (screen_size.x >> 1) + (int)lroundf((float)offset.x * scale);
	}
	else if (flags_is(anchor, UI_POS_RIGHT)) {
		pos.x = screen_size.x + (int)lroundf((float)offset.x * scale);
	}

	if (flags_is(anchor, UI_POS_TOP)) {
		pos.y = (int)lroundf((float)offset.y * scale);
	}
	else if (flags_is(anchor, UI_POS_MIDDLE)) {
		pos.y = (screen_size.y >> 1) + (int)lroundf((float)offset.y * scale);
	}
	else if (flags_is(anchor, UI_POS_BOTTOM)) {
		pos.y = screen_size.y + (int)lroundf((float)offset.y * scale);
	}

	return pos;
}

typedef struct {
	vec2i_t offset;
	int width;
	int height;
	int top;
	uint16_t texture;
} resolved_glyph_t;

// Decodes one UTF-8 code point and returns the number of bytes consumed.
static uint32_t ui_utf8_next(const char *text, int *length) {
	const unsigned char *s = (const unsigned char *)text;
	uint32_t c = s[0];

	if (c < 0x80) {
		*length = 1;
		return c;
	}
	if ((c & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) {
		*length = 2;
		return ((c & 0x1F) << 6) | (s[1] & 0x3F);
	}
	if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
		*length = 3;
		return ((c & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
	}
	if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
		*length = 4;
		return ((c & 0x07) << 18) | ((s[1] & 0x3F) << 12) | ((s[2] & 0x3F) << 6) | (s[3] & 0x3F);
	}
	*length = 1;
	return 0xFFFD;
}

static int ui_ascii_glyph_index(uint32_t c) {
	if (c >= 'A' && c <= 'Z') {
		return (int)(c - 'A');
	}
	if (c >= '0' && c <= '9') {
		return (int)(c - '0' + 26);
	}
	if (c == ':') {
		return 36;
	}
	if (c == '.') {
		return 37;
	}
	return -1;
}

static bool ui_resolve_glyph(uint32_t c, ui_text_size_t size, resolved_glyph_t *out) {
	if (c >= 'a' && c <= 'z') {
		c -= 'a' - 'A';
	}

	int index = ui_ascii_glyph_index(c);
	if (index >= 0 && index < 38) {
		char_set_t *cs = &char_set[size];
		out->offset = cs->glyphs[index].offset;
		out->width = cs->glyphs[index].width;
		out->height = cs->height;
		out->top = 0;
		out->texture = cs->texture;
		return true;
	}

	for (int i = 0; i < UI_PL_GLYPH_COUNT; i++) {
		const ui_pl_glyph_t *extra = &ui_pl_glyphs[size][i];
		if (extra->codepoint == c) {
			out->offset = vec2i(extra->x, extra->y);
			out->width = extra->w;
			out->height = extra->h;
			out->top = extra->top;
			out->texture = pl_font_texture;
			return true;
		}
	}
	return false;
}

int ui_char_width(char c, ui_text_size_t size) {
	if (c == ' ') {
		return 8;
	}
	uint32_t cp = (unsigned char)c;
	resolved_glyph_t glyph;
	return ui_resolve_glyph(cp, size, &glyph) ? glyph.width : 0;
}

int ui_text_width(const char *text, ui_text_size_t size) {
	int width = 0;

	for (int i = 0; text[i] != 0;) {
		int length = 0;
		uint32_t cp = ui_utf8_next(text + i, &length);
		i += length;

		if (cp == ' ') {
			width += 8;
			continue;
		}
		resolved_glyph_t glyph;
		if (ui_resolve_glyph(cp, size, &glyph)) {
			width += glyph.width;
		}
	}

	return width;
}

int ui_number_width(int num, ui_text_size_t size) {
	char text_buffer[16];
	text_buffer[15] = '\0';

	int i;
	for (i = 14; i > 0; i--) {
		text_buffer[i] = '0' + (num % 10);
		num = num / 10;
		if (num == 0) {
			break;
		}
	}
	return ui_text_width(text_buffer + i, size);
}

void ui_draw_time(float time, vec2i_t pos, ui_text_size_t size, rgba_t color) {
	int msec = time * 1000;
	int tenths = (msec / 100) % 10;
	int secs = (msec / 1000) % 60;
	int mins = msec / (60 * 1000);

	char text_buffer[8];
	text_buffer[0] = '0' + (mins / 10) % 10;
	text_buffer[1] = '0' + mins % 10;
	text_buffer[2] = ':';
	text_buffer[3] = '0' + secs / 10;
	text_buffer[4] = '0' + secs % 10;
	text_buffer[5] = '.';
	text_buffer[6] = '0' + tenths;
	text_buffer[7] = '\0';
	ui_draw_text(text_buffer, pos, size, color);
}

void ui_draw_number(int num, vec2i_t pos, ui_text_size_t size, rgba_t color) {
	char text_buffer[16];
	text_buffer[15] = '\0';

	int i;
	for (i = 14; i > 0; i--) {
		text_buffer[i] = '0' + (num % 10);
		num = num / 10;
		if (num == 0) {
			break;
		}
	}
	ui_draw_text(text_buffer + i, pos, size, color);
}

void ui_draw_text(const char *text, vec2i_t pos, ui_text_size_t size, rgba_t color) {
	float scale = ui_effective_scale();
	float pen_x = 0.0f;

	for (int i = 0; text[i] != 0;) {
		int length = 0;
		uint32_t cp = ui_utf8_next(text + i, &length);
		i += length;

		if (cp == ' ') {
			pen_x += 8.0f * scale;
			continue;
		}
		resolved_glyph_t glyph;
		if (!ui_resolve_glyph(cp, size, &glyph)) {
			continue;
		}
		vec2i_t glyph_size = vec2i(glyph.width, glyph.height);
		vec2i_t draw_pos = vec2i(
			pos.x + (int)lroundf(pen_x),
			pos.y - (int)lroundf((float)glyph.top * scale)
		);
		render_push_2d_tile(draw_pos, glyph.offset, glyph_size, ui_scaled(glyph_size), color, glyph.texture);
		pen_x += (float)glyph.width * scale;
	}
}

void ui_draw_image(vec2i_t pos, uint16_t texture) {
	vec2i_t scaled_size = ui_scaled(render_texture_size(texture));
	render_push_2d(pos, scaled_size, rgba(128, 128, 128, 255), texture);
}

void ui_draw_icon(ui_icon_type_t icon, vec2i_t pos, rgba_t color) {
	render_push_2d(pos, ui_scaled(render_texture_size(icon_textures[icon])), color, icon_textures[icon]);
}

void ui_draw_text_centered(const char *text, vec2i_t pos, ui_text_size_t size, rgba_t color) {
	pos.x -= (int)lroundf((float)ui_text_width(text, size) * ui_effective_scale() * 0.5f);
	ui_draw_text(text, pos, size, color);
}
