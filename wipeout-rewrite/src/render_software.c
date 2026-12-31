#include "platform.h"
#ifdef __WIIU__
#include "platform_wiiu.h"
#endif
#include "render.h"
#include "mem.h"
#include "utils.h"
#include "types.h"

#define NEAR_PLANE 16.0
#define TEXTURES_MAX 1024
#define TRIS_BUFFER_SIZE 4096

typedef struct {
	vec2i_t size;
	rgba_t *pixels;
} render_texture_t;

typedef struct {
	vec4_t clip_pos;
	vec2_t uv;
	vec4_t color;
} clip_vert_t;

typedef struct {
	render_texture_t *texture;
	clip_vert_t verts[3];
	float sort_z;
} clip_tris_t;

static void draw_tris(clip_tris_t t);
static void render_flush(void);

static rgba_t *screen_buffer;
static int32_t screen_pitch;
static int32_t screen_ppr;
static vec2i_t screen_size;
static float far_plane = RENDER_FADEOUT_FAR;
// 16-bit fixed-point depth (0 = near, 0xFFFF = cleared/far). Compared with
// the old float buffer this halves depth memory traffic and turns the
// per-pixel depth test/write in the fast path into integer operations.
// The fast path interpolates it as 16.15 fixed point in a uint32_t.
static uint16_t *depth_buffer;
static uint32_t depth_buffer_len;

static bool view_2d = false;

static render_blend_mode_t blend_mode = RENDER_BLEND_NORMAL;
static bool depth_write_enabled = true;
static bool depth_test_enabled = true;
static bool depth_clear_only = false;
static float depth_offset = 0.0f;
static bool cull_backface_enabled = false;

static mat4_t view_mat = mat4_identity();
static mat4_t mvp_mat = mat4_identity();
static mat4_t projection_mat = mat4_identity();
static mat4_t sprite_mat = mat4_identity();

static render_texture_t textures[TEXTURES_MAX];
static uint32_t textures_len;

uint16_t RENDER_NO_TEXTURE;

int32_t tris_buffer_len = 0;
clip_tris_t tris_buffer[TRIS_BUFFER_SIZE];

// Intra-frame counts
static render_stats_t running_stats = {0};
// Previous frame's total stats (copy of running_stats in render_frame_end())
static render_stats_t end_stats = {0};


void render_init(vec2i_t screen_size) {
	render_set_screen_size(screen_size);
	textures_len = 0;

	rgba_t white_pixels[4] = {
		rgba(128,128,128,255), rgba(128,128,128,255),
		rgba(128,128,128,255), rgba(128,128,128,255)
	};
	RENDER_NO_TEXTURE = render_texture_create(2, 2, white_pixels);
}

void render_cleanup(void) {
	free(depth_buffer);
	depth_buffer = NULL;
	depth_buffer_len = 0;
}

static void update_projection_matrix(void) {
	float aspect = (float)screen_size.x / (float)screen_size.y;
	float fov = (73.75 / 180.0) * M_PI;
	float f = 1.0 / tan(fov / 2);
	float nf = 1.0 / (NEAR_PLANE - far_plane);
	projection_mat = mat4(
		f / aspect, 0, 0, 0,
		0, f, 0, 0, 
		0, 0, (far_plane + NEAR_PLANE) * nf, -1, 
		0, 0, 2 * far_plane * NEAR_PLANE * nf, 0
	);
}

void render_set_screen_size(vec2i_t size) {
	screen_size = size;
	error_if(size.x <= 0 || size.y <= 0, "Invalid screen size %d x %d", size.x, size.y);

	uint32_t pixel_count = (uint32_t)size.x * (uint32_t)size.y;
	if (pixel_count != depth_buffer_len) {
		// This is where our own memory model falls apart. We cannot reallocate
		// in bump memory. Maybe use a fixed allocation with maximum size
		// instead?
		// Since this whole renderer is only a toy we just malloc() for now.
		uint16_t *resized = realloc(depth_buffer, pixel_count * sizeof(uint16_t));
		error_if(resized == NULL, "Failed to allocate depth buffer");
		depth_buffer = resized;
		depth_buffer_len = pixel_count;
	}

	update_projection_matrix();
}

void render_set_resolution(render_resolution_t res) {}
void render_set_post_effect(render_post_effect_t post) {}

vec2i_t render_size(void) {
	return screen_size;
}

void render_frame_prepare(void) {
#ifdef __WIIU__
	float wanted_far_plane = wiiu_draw_distance();
	if (wanted_far_plane != far_plane) {
		far_plane = wanted_far_plane;
		update_projection_matrix();
	}
#endif

	screen_buffer = platform_get_screenbuffer(&screen_pitch);
	screen_ppr = screen_pitch / sizeof(rgba_t);

	rgba_t clear_color = rgba(0, 0, 0, 255);
	uint32_t screen_buffer_len = (screen_pitch / sizeof(rgba_t)) * screen_size.y;
	for (int i = 0; i < screen_buffer_len; i++) {
		screen_buffer[i] = clear_color;
	}

	memset(depth_buffer, 0xFF, (size_t)depth_buffer_len * sizeof(uint16_t));

	running_stats.num_tris = 0;
	running_stats.num_draw_calls = 0;
}

void render_frame_end(void) {
	render_flush();
	memcpy(&end_stats, &running_stats, sizeof(render_stats_t));
}

const render_stats_t* render_frame_get_stats(void) {
	return &end_stats;
}

void render_set_view(vec3_t pos, vec3_t angles) {
	view_2d = false;
	render_set_depth_clear_test(false);
	render_set_depth_write(true);
	render_set_depth_test(true);

	view_mat = mat4_identity();
	mat4_set_translation(&view_mat, vec3(0, 0, 0));
	mat4_set_roll_pitch_yaw(&view_mat, vec3(angles.x, -angles.y + M_PI, angles.z + M_PI));
	mat4_translate(&view_mat, vec3_inv(pos));
	mat4_set_yaw_pitch_roll(&sprite_mat, vec3(-angles.x, angles.y - M_PI, 0));

	render_set_model_mat(&mat4_identity());
}

void render_set_view_2d(void) {
	view_2d = true;
	render_set_depth_clear_test(false);
	render_set_depth_test(false);
	render_set_depth_write(false);

	float near = -1;
	float far = 1;
	float left = 0;
	float right = screen_size.x;
	float bottom = screen_size.y;
	float top = 0;
	float lr = 1 / (left - right);
	float bt = 1 / (bottom - top);
	float nf = 1 / (near - far);
	mvp_mat = mat4(
		-2 * lr,  0,  0,  0,
		0,  -2 * bt,  0,  0,
		0,		0,  2 * nf,	0, 
		(left + right) * lr, (top + bottom) * bt, (far + near) * nf, 1
	);
}

void render_set_model_mat(mat4_t *m) {
	mat4_t vm_mat;
	mat4_mul(&vm_mat, &view_mat, m);
	mat4_mul(&mvp_mat, &projection_mat, &vm_mat);
}

void render_set_depth_write(bool enabled) {
	render_flush();
	depth_write_enabled = enabled;
}
void render_set_depth_test(bool enabled) {
	render_flush();
	depth_test_enabled = enabled;
}
void render_set_depth_offset(float offset) {
	render_flush();
	depth_offset = offset;
}
void render_set_depth_clear_test(bool enabled) {
	render_flush();
	depth_clear_only = enabled;
}
void render_set_screen_position(vec2_t pos) {}

void render_set_blend_mode(render_blend_mode_t mode) {
	render_flush();
	blend_mode = mode;
}

void render_set_cull_backface(bool enabled) {
	render_flush();
	cull_backface_enabled = enabled;
}

vec3_t render_transform(vec3_t pos) {
	return vec4_perspective_divide(vec3_transform_perspective(vec3_transform(pos, &view_mat), &projection_mat));
}


static int sort_sw_tris_by_depth(const void *a, const void *b) {
	const clip_tris_t *ta = (const clip_tris_t *)a;
	const clip_tris_t *tb = (const clip_tris_t *)b;
	if (ta->sort_z < tb->sort_z) return -1;
	if (ta->sort_z > tb->sort_z) return 1;
	return 0;
}

static void render_flush(void) {
	// Sort tris by depth and draw front to back to minimize overdraw. The final
	// pixel color calculation is only a small part of the whole triangle
	// rasterization, but it still helps a little to skip it when depth testing.

	qsort(tris_buffer, tris_buffer_len, sizeof(clip_tris_t), sort_sw_tris_by_depth);

	running_stats.num_tris += tris_buffer_len;
	// Not draw calls but draw buffer sorts
	running_stats.num_draw_calls++;

	for (int i = 0; i < tris_buffer_len; i++) {
		draw_tris(tris_buffer[i]);
	}
	tris_buffer_len = 0;
}

static vec4_t rgba_to_vec4(rgba_t c) {
	return vec4(
		min(c.r * 2, 255) * (1.0/255.0),
		min(c.g * 2, 255) * (1.0/255.0),
		min(c.b * 2, 255) * (1.0/255.0),
		c.a * (1.0/255.0)
	);
}

static int clip_near(clip_vert_t *in, int in_len, clip_vert_t *out) {
	if (in_len < 3) {
		return 0;
	}

	int out_len = 0;
	clip_vert_t prev = in[in_len - 1];
	bool prev_in = (prev.clip_pos.z >= -prev.clip_pos.w);

	for (int i = 0; i < in_len; i++) {
		clip_vert_t curr = in[i];
		bool curr_in = (curr.clip_pos.z >= -curr.clip_pos.w);

		if (prev_in != curr_in) {
			float a = prev.clip_pos.z + prev.clip_pos.w;
			float b = curr.clip_pos.z + curr.clip_pos.w;
			float t = a / (a - b);
			out[out_len++] = (clip_vert_t){
				.clip_pos = vec4_lerp(prev.clip_pos, curr.clip_pos, t),
				.uv = vec2_lerp(prev.uv, curr.uv, t),
				.color = vec4_lerp(prev.color, curr.color, t)
			};
		}

		if (curr_in) {
			out[out_len++] = curr;
		}

		prev = curr;
		prev_in = curr_in;
	}

	return out_len;
}

void render_push_tris(tris_t tris, uint16_t texture_index) {
	if (tris_buffer_len >= TRIS_BUFFER_SIZE - 8) {
		render_flush();
	}

	error_if(texture_index >= textures_len, "Invalid texture %d", texture_index);
	render_texture_t *texture = &textures[texture_index];

	vec4_t color0 = rgba_to_vec4(tris.vertices[0].color);
	vec4_t color1 = rgba_to_vec4(tris.vertices[1].color);
	vec4_t color2 = rgba_to_vec4(tris.vertices[2].color);

	clip_vert_t in[3] = {
		{.clip_pos = vec3_transform_perspective(tris.vertices[0].pos, &mvp_mat), .uv = tris.vertices[0].uv, .color = color0},
		{.clip_pos = vec3_transform_perspective(tris.vertices[1].pos, &mvp_mat), .uv = tris.vertices[1].uv, .color = color1},
		{.clip_pos = vec3_transform_perspective(tris.vertices[2].pos, &mvp_mat), .uv = tris.vertices[2].uv, .color = color2},
	};
	clip_vert_t clipped[8];
	clip_vert_t *cv = in;
	int clipped_len = 3;

	// Fast path: if all vertices are inside the near plane, clip_near() would
	// only copy the triangle into its output array. Skip that copy for the
	// common case (most visible triangles).
	if (!(in[0].clip_pos.z >= -in[0].clip_pos.w &&
	      in[1].clip_pos.z >= -in[1].clip_pos.w &&
	      in[2].clip_pos.z >= -in[2].clip_pos.w)) {
		clipped_len = clip_near(in, len(in), clipped);
		cv = clipped;
	}
	if (clipped_len < 3) {
		return;
	}

	// Conservative frustum rejection: discard the triangle only when every
	// remaining vertex lies beyond the same clip-space side plane. Off-screen
	// track sections no longer waste perspective divides, sorting and two
	// clipping passes per triangle.
	{
		bool all_left = true, all_right = true;
		bool all_bottom = true, all_top = true, all_far = true;
		for (int i = 0; i < clipped_len; i++) {
			const vec4_t p = cv[i].clip_pos;
			if (p.x > -p.w) all_left = false;
			if (p.x <  p.w) all_right = false;
			if (p.y > -p.w) all_bottom = false;
			if (p.y <  p.w) all_top = false;
			if (p.z <  p.w) all_far = false;
		}
		if (all_left || all_right || all_bottom || all_top || all_far) {
			return;
		}
	}

	// Perspective divide the screen space tris now. We don't need the original
	// position anymore, so just overwrite.
	for (int i = 0; i < clipped_len; i++) {
		vec3_t d = vec4_perspective_divide(cv[i].clip_pos);
		cv[i].clip_pos.x = d.x;
		cv[i].clip_pos.y = d.y;
		cv[i].clip_pos.z = d.z;
	}

	for (int i = 1; i < clipped_len - 1; i++) {
		tris_buffer[tris_buffer_len++] = (clip_tris_t){
			.texture = texture,
			.verts = {cv[0], cv[i], cv[i + 1]},
			.sort_z = cv[0].clip_pos.z + cv[i].clip_pos.z + cv[i + 1].clip_pos.z
		};
	}
}

void render_push_sprite(vec3_t pos, vec2i_t size, rgba_t color, uint16_t texture_index) {
	error_if(texture_index >= textures_len, "Invalid texture %d", texture_index);

	vec3_t p0 = vec3_add(pos, vec3_transform(vec3(-size.x * 0.5, -size.y * 0.5, 0), &sprite_mat));
	vec3_t p1 = vec3_add(pos, vec3_transform(vec3( size.x * 0.5, -size.y * 0.5, 0), &sprite_mat));
	vec3_t p2 = vec3_add(pos, vec3_transform(vec3(-size.x * 0.5,  size.y * 0.5, 0), &sprite_mat));
	vec3_t p3 = vec3_add(pos, vec3_transform(vec3( size.x * 0.5,  size.y * 0.5, 0), &sprite_mat));

	render_texture_t *t = &textures[texture_index];
	render_push_tris((tris_t){
		.vertices = {
			{.pos = p0, .uv = {0, 0}, .color = color},
			{.pos = p1, .uv = {0 + t->size.x ,0}, .color = color},
			{.pos = p2, .uv = {0, 0 + t->size.y}, .color = color},
		}
	}, texture_index);
	render_push_tris((tris_t){
		.vertices = {
			{.pos = p2, .uv = {0, 0 + t->size.y}, .color = color},
			{.pos = p1, .uv = {0 + t->size.x, 0}, .color = color},
			{.pos = p3, .uv = {0 + t->size.x, 0 + t->size.y}, .color = color},
		}
	}, texture_index);
}

void render_push_2d(vec2i_t pos, vec2i_t size, rgba_t color, uint16_t texture_index) {
	render_push_2d_tile(pos, vec2i(0, 0), render_texture_size(texture_index), size, color, texture_index);
}

void render_push_2d_tile(vec2i_t pos, vec2i_t uv_offset, vec2i_t uv_size, vec2i_t size, rgba_t color, uint16_t texture_index) {
	error_if(texture_index >= textures_len, "Invalid texture %d", texture_index);
	render_push_tris((tris_t){
		.vertices = {
			{.pos = {pos.x, pos.y + size.y, 0}, .uv = {uv_offset.x , uv_offset.y + uv_size.y}, .color = color},
			{.pos = {pos.x + size.x, pos.y, 0}, .uv = {uv_offset.x +  uv_size.x, uv_offset.y}, .color = color},
			{.pos = {pos.x, pos.y, 0}, .uv = {uv_offset.x , uv_offset.y}, .color = color},
		}
	}, texture_index);

	render_push_tris((tris_t){
		.vertices = {
			{.pos = {pos.x + size.x, pos.y + size.y, 0}, .uv = {uv_offset.x + uv_size.x, uv_offset.y + uv_size.y}, .color = color},
			{.pos = {pos.x + size.x, pos.y, 0}, .uv = {uv_offset.x + uv_size.x, uv_offset.y}, .color = color},
			{.pos = {pos.x, pos.y + size.y, 0}, .uv = {uv_offset.x , uv_offset.y + uv_size.y}, .color = color},
		}
	}, texture_index);
}


uint16_t render_texture_create(uint32_t width, uint32_t height, rgba_t *pixels) {
	error_if(textures_len >= TEXTURES_MAX, "TEXTURES_MAX reached");

	uint32_t byte_size = width * height * sizeof(rgba_t);
	uint16_t texture_index = textures_len;
	
	textures[texture_index] = (render_texture_t){{width, height}, mem_bump(byte_size)};
	memcpy(textures[texture_index].pixels, pixels, byte_size);

	textures_len++;
	return texture_index;
}

vec2i_t render_texture_size(uint16_t texture_index) {
	error_if(texture_index >= textures_len, "Invalid texture %d", texture_index);
	return textures[texture_index].size;
}

void render_texture_replace_pixels(int16_t texture_index, rgba_t *pixels) {
	error_if(texture_index >= textures_len, "Invalid texture %d", texture_index);
	render_texture_t *t = &textures[texture_index];
	memcpy(t->pixels, pixels, t->size.x * t->size.y * sizeof(rgba_t));
}

uint16_t render_textures_len(void) {
	return textures_len;
}

void render_textures_reset(uint16_t len) {
	error_if(len > textures_len, "Invalid texture reset len %d >= %d", len, textures_len);
	textures_len = len;
}

void render_textures_dump(const char *path) {}



// Rasterizer ------------------------------------------------------------------

typedef struct {
	vec2_t p;     // Screen-space (x, y)
	float z;      // NDC Depth
	float q;      // 1/w
	vec2_t uv_q;  // uv * q
	vec4_t col_q; // rgba * q (floats 0-255)
} ss_vertex_t;

typedef struct {
	float z, q;
	vec2_t uv_q;
	vec4_t col_q;
} ss_interpolants_t;

static inline rgba_t color_mix(rgba_t in, rgba_t out) {
	float t = out.a/255.0;
	return rgba(
		lerp(in.r, out.r, t),
		lerp(in.g, out.g, t),
		lerp(in.b, out.b, t),
		255
	);
}

static inline rgba_t color_add(rgba_t in, rgba_t out) {
	float t = out.a/255.0;
	return rgba(
		min(in.r + out.r * t, 255),
		min(in.g + out.g * t, 255),
		min(in.b + out.b * t, 255),
		255
	);
}

static ss_interpolants_t lerp_it(ss_vertex_t a, ss_vertex_t b, float t);

// Exact floor(x / 255) for 0 <= x <= 65025 (255 * 255).
static inline uint32_t div255_u32(uint32_t x) {
	return (x + 1u + (x >> 8)) >> 8;
}

// Depth is stored as a full 16-bit value in a uint16_t. During rasterization
// the flat path interpolates it as 16.15 fixed point shifted to the top of a
// uint32_t: 0xFFFF << 15 still fits in a signed 32-bit step, so the inner
// pixel loop needs only shift/compare/add and never touches float depth.
#define DEPTH_SCALE      65535.0f
#define DEPTH_FX_SHIFT   15
#define DEPTH_FX_SCALE   (DEPTH_SCALE * (float)(1u << DEPTH_FX_SHIFT))

// Positive reciprocal. On the Wii U's Espresso (PowerPC 750CL) use the
// hardware reciprocal estimate (fres) followed by one Newton-Raphson step:
// the estimate is accurate to about 12 bits, so one step is already good to
// full single precision. On other hosts fall back to a normal division.
// Only called for q > 1e-6f.
static inline float fast_rcp(float x) {
	// The affine 2D path has q == 1 and must stay exactly 1: a tiny
	// underestimate would shift pixel-aligned UI textures by one texel.
	if (x == 1.0f) {
		return 1.0f;
	}
#ifdef __PPC__
	float r;
	__asm__ ("fres %0,%1" : "=f"(r) : "f"(x));
	r = r * (2.0f - x * r);
	return r;
#else
	return 1.0f / x;
#endif
}

typedef struct {
	rgba_t *screen_ptr;
	uint16_t *depth_ptr;
	int32_t line_len;
	int32_t tex_w;
	int32_t tex_h;
	const rgba_t *texels;
	uint32_t cr;
	uint32_t cg;
	uint32_t cb;
	float q;
	float dq;
	vec2_t uv_q;
	vec2_t duv_q;
	uint32_t z_fx;
	uint32_t dz_fx;
} flat_span_t;

// One span loop per state combination. The state flags are preprocessor
// constants, so the compiler removes every per-pixel depth/blend-mode branch
// that used to live inside the hot loop (depth test on/off, depth write
// on/off, normal/additive blending, affine 2D blits).
#define DEFINE_FLAT_SPAN(NAME, USE_DEPTH_TEST, USE_DEPTH_WRITE, IS_LIGHTER, AFFINE, CLEAR_ONLY) \
static void NAME(flat_span_t *s) { \
	for (int32_t i = 0; i <= s->line_len; i++) { \
		uint32_t d16 = 0; \
		bool visible = true; \
		if ((USE_DEPTH_TEST && !CLEAR_ONLY) || USE_DEPTH_WRITE) { \
			d16 = s->z_fx >> DEPTH_FX_SHIFT; \
		} \
		if (USE_DEPTH_TEST) { \
			if (CLEAR_ONLY) { \
				visible = s->depth_ptr[i] == 0xFFFFu; \
			} \
			else { \
				visible = d16 <= (uint32_t)s->depth_ptr[i]; \
			} \
		} \
		if (visible && (AFFINE || s->q > 1e-6f)) { \
			vec2_t uv; \
			if (AFFINE) { \
				uv = s->uv_q; \
			} \
			else { \
				float iq = fast_rcp(s->q); \
				uv = vec2_mulf(s->uv_q, iq); \
			} \
			uint32_t ux = (uint32_t)uv.x; \
			uint32_t uy = (uint32_t)uv.y; \
			int32_t tx = (ux < (uint32_t)s->tex_w) ? (int32_t)ux : s->tex_w - 1; \
			int32_t ty = (uy < (uint32_t)s->tex_h) ? (int32_t)uy : s->tex_h - 1; \
			rgba_t texel = s->texels[ty * s->tex_w + tx]; \
			if (texel.a != 0) { \
				uint32_t r = div255_u32((uint32_t)texel.r * s->cr); \
				uint32_t g = div255_u32((uint32_t)texel.g * s->cg); \
				uint32_t b = div255_u32((uint32_t)texel.b * s->cb); \
				rgba_t *dst = &s->screen_ptr[i]; \
				if (IS_LIGHTER) { \
					uint32_t add_r = div255_u32(r * (uint32_t)texel.a); \
					uint32_t add_g = div255_u32(g * (uint32_t)texel.a); \
					uint32_t add_b = div255_u32(b * (uint32_t)texel.a); \
					uint32_t nr = (uint32_t)dst->r + add_r; \
					uint32_t ng = (uint32_t)dst->g + add_g; \
					uint32_t nb = (uint32_t)dst->b + add_b; \
					dst->r = (uint8_t)(nr > 255u ? 255u : nr); \
					dst->g = (uint8_t)(ng > 255u ? 255u : ng); \
					dst->b = (uint8_t)(nb > 255u ? 255u : nb); \
					dst->a = 255; \
				} \
				else if (texel.a == 255) { \
					dst->r = (uint8_t)r; \
					dst->g = (uint8_t)g; \
					dst->b = (uint8_t)b; \
					dst->a = 255; \
				} \
				else { \
					uint32_t sa = (uint32_t)texel.a; \
					uint32_t ia = 255u - sa; \
					dst->r = (uint8_t)div255_u32((uint32_t)dst->r * ia + r * sa); \
					dst->g = (uint8_t)div255_u32((uint32_t)dst->g * ia + g * sa); \
					dst->b = (uint8_t)div255_u32((uint32_t)dst->b * ia + b * sa); \
					dst->a = 255; \
				} \
				if (USE_DEPTH_WRITE) { \
					s->depth_ptr[i] = (uint16_t)d16; \
				} \
			} \
		} \
		if ((USE_DEPTH_TEST && !CLEAR_ONLY) || USE_DEPTH_WRITE) { \
			s->z_fx += s->dz_fx; \
		} \
		if (!AFFINE) { \
			s->q += s->dq; \
		} \
		s->uv_q = vec2_add(s->uv_q, s->duv_q); \
	} \
}

DEFINE_FLAT_SPAN(raster_flat_d0_w0_n, 0, 0, 0, 0, 0)
DEFINE_FLAT_SPAN(raster_flat_d0_w0_l, 0, 0, 1, 0, 0)
DEFINE_FLAT_SPAN(raster_flat_d0_w1_n, 0, 1, 0, 0, 0)
DEFINE_FLAT_SPAN(raster_flat_d0_w1_l, 0, 1, 1, 0, 0)
DEFINE_FLAT_SPAN(raster_flat_d1_w0_n, 1, 0, 0, 0, 0)
DEFINE_FLAT_SPAN(raster_flat_d1_w0_l, 1, 0, 1, 0, 0)
DEFINE_FLAT_SPAN(raster_flat_d1_w1_n, 1, 1, 0, 0, 0)
DEFINE_FLAT_SPAN(raster_flat_d1_w1_l, 1, 1, 1, 0, 0)
DEFINE_FLAT_SPAN(raster_flat_2d_n, 0, 0, 0, 1, 0)
DEFINE_FLAT_SPAN(raster_flat_2d_l, 0, 0, 1, 1, 0)
DEFINE_FLAT_SPAN(raster_flat_clear_n, 1, 0, 0, 0, 1)
DEFINE_FLAT_SPAN(raster_flat_clear_l, 1, 0, 1, 0, 1)

static void raster_flat_span(flat_span_t *s) {
	bool lighter = blend_mode == RENDER_BLEND_LIGHTER;

	if (depth_clear_only && !depth_write_enabled) {
		if (lighter) {
			raster_flat_clear_l(s);
		}
		else {
			raster_flat_clear_n(s);
		}
		return;
	}

	if (view_2d && !depth_test_enabled && !depth_write_enabled) {
		if (lighter) {
			raster_flat_2d_l(s);
		}
		else {
			raster_flat_2d_n(s);
		}
		return;
	}

	if (depth_test_enabled) {
		if (depth_write_enabled) {
			if (lighter) raster_flat_d1_w1_l(s);
			else raster_flat_d1_w1_n(s);
		}
		else {
			if (lighter) raster_flat_d1_w0_l(s);
			else raster_flat_d1_w0_n(s);
		}
	}
	else if (depth_write_enabled) {
		if (lighter) raster_flat_d0_w1_l(s);
		else raster_flat_d0_w1_n(s);
	}
	else {
		if (lighter) raster_flat_d0_w0_l(s);
		else raster_flat_d0_w0_n(s);
	}
}

// Fast path for flat-shaded, fully opaque-vertex triangles. These account for
// almost all track, sky and scene geometry. Colour modulation and blending are
// done with integer math, which avoids four byte->float conversions and four
// float->int conversions per covered pixel on the in-order PowerPC core.
static void draw_tris_flat(clip_tris_t t) {
	const vec4_t a = t.verts[0].clip_pos;
	const vec4_t b = t.verts[1].clip_pos;
	const vec4_t c = t.verts[2].clip_pos;

	if (cull_backface_enabled) {
		float signed_area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
		if (signed_area <= 0.0f) {
			return;
		}
	}

	const vec4_t col = t.verts[0].color;
	const uint32_t cr = (uint32_t)(clamp(col.x, 0.0f, 1.0f) * 255.0f + 0.5f);
	const uint32_t cg = (uint32_t)(clamp(col.y, 0.0f, 1.0f) * 255.0f + 0.5f);
	const uint32_t cb = (uint32_t)(clamp(col.z, 0.0f, 1.0f) * 255.0f + 0.5f);

	const int32_t tex_w = t.texture->size.x;
	const int32_t tex_h = t.texture->size.y;
	const rgba_t *texels = t.texture->pixels;

	float hw = screen_size.x * 0.5f;
	float hh = screen_size.y * 0.5f;

	float q0 = 1.0f / t.verts[0].clip_pos.w;
	float q1 = 1.0f / t.verts[1].clip_pos.w;
	float q2 = 1.0f / t.verts[2].clip_pos.w;

	// Same vertex layout as draw_tris(), but without colour interpolants.
	ss_vertex_t v[3] = {
		{
			.p = vec2(a.x * hw + hw, hh - a.y * hh), .z = a.z, .q = q0,
			.uv_q = vec2_mulf(t.verts[0].uv, q0),
		},
		{
			.p = vec2(b.x * hw + hw, hh - b.y * hh), .z = b.z, .q = q1,
			.uv_q = vec2_mulf(t.verts[1].uv, q1),
		},
		{
			.p = vec2(c.x * hw + hw, hh - c.y * hh), .z = c.z, .q = q2,
			.uv_q = vec2_mulf(t.verts[2].uv, q2),
		}
	};

	if (v[1].p.y < v[0].p.y) { swap(v[0], v[1]); }
	if (v[2].p.y < v[1].p.y) { swap(v[1], v[2]); }
	if (v[1].p.y < v[0].p.y) { swap(v[0], v[1]); }

	float total_dy = v[2].p.y - v[0].p.y;
	if (total_dy <= 0.0f) {
		return;
	}

	float depth_bias = 0.5f + (depth_offset / far_plane);
	int32_t y_start = max((int32_t)ceilf(v[0].p.y - 0.5f), 0);
	int32_t y_end   = min((int32_t)floorf(v[2].p.y - 0.5f), (int32_t)screen_size.y - 1);

	flat_span_t base = {
		.tex_w = tex_w,
		.tex_h = tex_h,
		.texels = texels,
		.cr = cr,
		.cg = cg,
		.cb = cb,
	};

	for (int32_t y = y_start; y <= y_end; y++) {
		float py = y + 0.5f;

		ss_interpolants_t it_left = lerp_it(v[0], v[2], (py - v[0].p.y) / total_dy);
		float x_left = lerp(v[0].p.x, v[2].p.x, (py - v[0].p.y) / total_dy);

		ss_interpolants_t it_right;
		float x_right;
		if (py < v[1].p.y) {
			float t = (py - v[0].p.y) / (v[1].p.y - v[0].p.y);
			it_right = lerp_it(v[0], v[1], t);
			x_right  = lerp(v[0].p.x, v[1].p.x, t);
		} else {
			float t = (py - v[1].p.y) / (v[2].p.y - v[1].p.y);
			it_right = lerp_it(v[1], v[2], t);
			x_right  = lerp(v[1].p.x, v[2].p.x, t);
		}

		if (x_left > x_right) {
			swap(x_left, x_right);
			swap(it_left, it_right);
		}

		int32_t x_s = max((int32_t)ceilf(x_left - 0.5f), 0);
		int32_t x_e = min((int32_t)floorf(x_right - 0.5f), (int32_t)screen_size.x - 1);
		float span_dx = x_right - x_left;
		if (x_s > x_e || span_dx <= 0.0f) {
			continue;
		}

		float inv_span = 1.0f / span_dx;
		float dq = (it_right.q - it_left.q) * inv_span;
		vec2_t duv_q = vec2_mulf(vec2_sub(it_right.uv_q, it_left.uv_q), inv_span);

		float offset = (x_s + 0.5f) - x_left;
		float q = it_left.q + dq * offset;
		vec2_t uv_q = vec2_add(it_left.uv_q, vec2_mulf(duv_q, offset));

		// Interpolate depth as clamped 16.15 fixed point. Since the clamp is
		// applied to the span endpoints, the inner pixel loop only needs a
		// shift, compare and add.
		float depth_left = clamp(it_left.z * 0.5f + depth_bias, 0.0f, 1.0f);
		float depth_right = clamp(it_right.z * 0.5f + depth_bias, 0.0f, 1.0f);
		float depth_dx = (depth_right - depth_left) * inv_span;
		float depth0 = clamp(depth_left + depth_dx * offset, 0.0f, 1.0f);

		flat_span_t span = base;
		span.screen_ptr = screen_buffer + screen_ppr * y + x_s;
		span.depth_ptr = depth_buffer + screen_size.x * y + x_s;
		span.line_len = x_e - x_s;
		span.q = q;
		span.dq = dq;
		span.uv_q = uv_q;
		span.duv_q = duv_q;
		span.z_fx = (uint32_t)(depth0 * DEPTH_FX_SCALE + 0.5f);
		span.dz_fx = (uint32_t)(int32_t)(depth_dx * DEPTH_FX_SCALE);
		raster_flat_span(&span);
	}
}

// Affine 2D path for coloured/Gouraud UI quads (vertex alpha < 1 or varying
// vertex colours). In the 2D view w == 1, so perspective correction and depth
// are unnecessary; only texture UV and RGBA vertex colours are interpolated.
typedef struct {
	vec2_t p;
	vec2_t uv;
	vec4_t col;
} g2d_vertex_t;

typedef struct {
	rgba_t *screen_ptr;
	int32_t line_len;
	int32_t tex_w;
	int32_t tex_h;
	const rgba_t *texels;
	vec2_t uv;
	vec2_t duv;
	vec4_t col;
	vec4_t dcol;
} gouraud2d_span_t;

#define DEFINE_2D_GOURAUD_SPAN(NAME, IS_LIGHTER) \
static void NAME(gouraud2d_span_t *s) { \
	for (int32_t i = 0; i <= s->line_len; i++) { \
		uint32_t ux = (uint32_t)s->uv.x; \
		uint32_t uy = (uint32_t)s->uv.y; \
		int32_t tx = (ux < (uint32_t)s->tex_w) ? (int32_t)ux : s->tex_w - 1; \
		int32_t ty = (uy < (uint32_t)s->tex_h) ? (int32_t)uy : s->tex_h - 1; \
		rgba_t texel = s->texels[ty * s->tex_w + tx]; \
		if (texel.a > 0) { \
			rgba_t color = { \
				.r = (uint8_t)(texel.r * s->col.x), \
				.g = (uint8_t)(texel.g * s->col.y), \
				.b = (uint8_t)(texel.b * s->col.z), \
				.a = (uint8_t)(texel.a * s->col.w + 0.5) \
			}; \
			if (IS_LIGHTER) { \
				s->screen_ptr[i] = color_add(s->screen_ptr[i], color); \
			} \
			else { \
				s->screen_ptr[i] = color.a == 255 \
					? color \
					: color_mix(s->screen_ptr[i], color); \
			} \
		} \
		s->uv = vec2_add(s->uv, s->duv); \
		s->col = vec4_add(s->col, s->dcol); \
	} \
}

DEFINE_2D_GOURAUD_SPAN(raster_2d_gouraud_n, 0)
DEFINE_2D_GOURAUD_SPAN(raster_2d_gouraud_l, 1)

static void draw_tris_2d_gouraud(clip_tris_t t) {
	const vec4_t a = t.verts[0].clip_pos;
	const vec4_t b = t.verts[1].clip_pos;
	const vec4_t c = t.verts[2].clip_pos;

	if (cull_backface_enabled) {
		float signed_area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
		if (signed_area <= 0.0f) {
			return;
		}
	}

	float hw = screen_size.x * 0.5f;
	float hh = screen_size.y * 0.5f;

	g2d_vertex_t v[3] = {
		{
			.p = vec2(a.x * hw + hw, hh - a.y * hh),
			.uv = t.verts[0].uv,
			.col = t.verts[0].color
		},
		{
			.p = vec2(b.x * hw + hw, hh - b.y * hh),
			.uv = t.verts[1].uv,
			.col = t.verts[1].color
		},
		{
			.p = vec2(c.x * hw + hw, hh - c.y * hh),
			.uv = t.verts[2].uv,
			.col = t.verts[2].color
		}
	};

	if (v[1].p.y < v[0].p.y) { swap(v[0], v[1]); }
	if (v[2].p.y < v[1].p.y) { swap(v[1], v[2]); }
	if (v[1].p.y < v[0].p.y) { swap(v[0], v[1]); }

	float total_dy = v[2].p.y - v[0].p.y;
	if (total_dy <= 0.0f) {
		return;
	}

	int32_t y_start = max((int32_t)ceilf(v[0].p.y - 0.5f), 0);
	int32_t y_end   = min((int32_t)floorf(v[2].p.y - 0.5f), (int32_t)screen_size.y - 1);

	gouraud2d_span_t base = {
		.tex_w = t.texture->size.x,
		.tex_h = t.texture->size.y,
		.texels = t.texture->pixels,
	};
	bool lighter = blend_mode == RENDER_BLEND_LIGHTER;

	for (int32_t y = y_start; y <= y_end; y++) {
		float py = y + 0.5f;

		float t_tl = (py - v[0].p.y) / total_dy;
		vec2_t uv_left = vec2_lerp(v[0].uv, v[2].uv, t_tl);
		vec4_t col_left = vec4_lerp(v[0].col, v[2].col, t_tl);
		float x_left = lerp(v[0].p.x, v[2].p.x, t_tl);

		vec2_t uv_right;
		vec4_t col_right;
		float x_right;
		if (py < v[1].p.y) {
			float t = (py - v[0].p.y) / (v[1].p.y - v[0].p.y);
			uv_right = vec2_lerp(v[0].uv, v[1].uv, t);
			col_right = vec4_lerp(v[0].col, v[1].col, t);
			x_right = lerp(v[0].p.x, v[1].p.x, t);
		}
		else {
			float t = (py - v[1].p.y) / (v[2].p.y - v[1].p.y);
			uv_right = vec2_lerp(v[1].uv, v[2].uv, t);
			col_right = vec4_lerp(v[1].col, v[2].col, t);
			x_right = lerp(v[1].p.x, v[2].p.x, t);
		}

		if (x_left > x_right) {
			swap(x_left, x_right);
			swap(uv_left, uv_right);
			swap(col_left, col_right);
		}

		int32_t x_s = max((int32_t)ceilf(x_left - 0.5f), 0);
		int32_t x_e = min((int32_t)floorf(x_right - 0.5f), (int32_t)screen_size.x - 1);
		float span_dx = x_right - x_left;
		if (x_s > x_e || span_dx <= 0.0f) {
			continue;
		}

		float inv_span = 1.0f / span_dx;
		vec2_t duv = vec2_mulf(vec2_sub(uv_right, uv_left), inv_span);
		vec4_t dcol = vec4_mulf(vec4_sub(col_right, col_left), inv_span);
		float offset = (x_s + 0.5f) - x_left;

		gouraud2d_span_t span = base;
		span.screen_ptr = screen_buffer + screen_ppr * y + x_s;
		span.line_len = x_e - x_s;
		span.uv = vec2_add(uv_left, vec2_mulf(duv, offset));
		span.duv = duv;
		span.col = vec4_add(col_left, vec4_mulf(dcol, offset));
		span.dcol = dcol;
		if (lighter) {
			raster_2d_gouraud_l(&span);
		}
		else {
			raster_2d_gouraud_n(&span);
		}
	}
}

static ss_interpolants_t lerp_it(ss_vertex_t a, ss_vertex_t b, float t) {
	return (ss_interpolants_t){
		.z	 = lerp(a.z, b.z, t),
		.q	 = lerp(a.q, b.q, t),
		.uv_q  = vec2_lerp(a.uv_q, b.uv_q, t),
		.col_q = vec4_lerp(a.col_q, b.col_q, t)
	};
}

void draw_tris(clip_tris_t t) {
	const vec4_t a = t.verts[0].clip_pos;
	const vec4_t b = t.verts[1].clip_pos;
	const vec4_t c = t.verts[2].clip_pos;

	if (cull_backface_enabled) {
		float signed_area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
		if (signed_area <= 0.0f) {
			return;
		}
	}

	// Interpolating vertex colors is surprisingly expensive, so let's check
	// if we really need to do that.
	bool is_flat = 
		t.verts[0].color.x == t.verts[1].color.x && t.verts[0].color.y == t.verts[1].color.y && 
		t.verts[0].color.z == t.verts[1].color.z && t.verts[0].color.w == t.verts[1].color.w &&
		t.verts[0].color.x == t.verts[2].color.x && t.verts[0].color.y == t.verts[2].color.y && 
		t.verts[0].color.z == t.verts[2].color.z && t.verts[0].color.w == t.verts[2].color.w;

	if (is_flat && t.verts[0].color.w >= 0.999f) {
		draw_tris_flat(t);
		return;
	}

	if (view_2d && !depth_test_enabled && !depth_write_enabled) {
		draw_tris_2d_gouraud(t);
		return;
	}

	float hw = screen_size.x * 0.5f;
	float hh = screen_size.y * 0.5f;

	float q0 = 1.0f / t.verts[0].clip_pos.w;
	float q1 = 1.0f / t.verts[1].clip_pos.w;
	float q2 = 1.0f / t.verts[2].clip_pos.w;

	ss_vertex_t v[3] = {
		{
			.p = vec2(a.x * hw + hw, hh - a.y * hh), .z = a.z, .q = q0, 
			.uv_q = vec2_mulf(t.verts[0].uv, q0), 
			.col_q = vec4_mulf(t.verts[0].color, q0)
		},
		{
			.p = vec2(b.x * hw + hw, hh - b.y * hh), .z = b.z, .q = q1, 
			.uv_q = vec2_mulf(t.verts[1].uv, q1), 
			.col_q = vec4_mulf(t.verts[1].color, q1)
		},
		{
			.p = vec2(c.x * hw + hw, hh - c.y * hh), .z = c.z, .q = q2, 
			.uv_q = vec2_mulf(t.verts[2].uv, q2), 
			.col_q = vec4_mulf(t.verts[2].color, q2)
		}
	};


	if (v[1].p.y < v[0].p.y) { swap(v[0], v[1]); }
	if (v[2].p.y < v[1].p.y) { swap(v[1], v[2]); }
	if (v[1].p.y < v[0].p.y) { swap(v[0], v[1]); }

	float total_dy = v[2].p.y - v[0].p.y;
	if (total_dy <= 0.0f) {
		return;
	}

	float depth_bias = 0.5f + (depth_offset / far_plane);
	int32_t y_start = max((int32_t)ceilf(v[0].p.y - 0.5f), 0);
	int32_t y_end   = min((int32_t)floorf(v[2].p.y - 0.5f), (int32_t)screen_size.y - 1);

	for (int32_t y = y_start; y <= y_end; y++) {
		float py = y + 0.5f;
		
		ss_interpolants_t it_left = lerp_it(v[0], v[2], (py - v[0].p.y) / total_dy);
		float x_left = lerp(v[0].p.x, v[2].p.x, (py - v[0].p.y) / total_dy);

		ss_interpolants_t it_right;
		float x_right;
		if (py < v[1].p.y) {
			float t = (py - v[0].p.y) / (v[1].p.y - v[0].p.y);
			it_right = lerp_it(v[0], v[1], t);
			x_right  = lerp(v[0].p.x, v[1].p.x, t);
		} else {
			float t = (py - v[1].p.y) / (v[2].p.y - v[1].p.y);
			it_right = lerp_it(v[1], v[2], t);
			x_right  = lerp(v[1].p.x, v[2].p.x, t);
		}

		if (x_left > x_right) {
			swap(x_left, x_right);
			swap(it_left, it_right);
		}

		int32_t x_s = max((int32_t)ceilf(x_left - 0.5f), 0);
		int32_t x_e = min((int32_t)floorf(x_right - 0.5f), (int32_t)screen_size.x - 1);
		float span_dx = x_right - x_left;
		if (x_s > x_e || span_dx <= 0.0f) {
			continue;
		}

		float inv_span = 1.0f / span_dx;
		ss_interpolants_t it_gradient = {
			.z	 = (it_right.z - it_left.z) * inv_span,
			.q	 = (it_right.q - it_left.q) * inv_span,
			.uv_q  = vec2_mulf(vec2_sub(it_right.uv_q, it_left.uv_q), inv_span),
			.col_q = vec4_mulf(vec4_sub(it_right.col_q, it_left.col_q), inv_span)
		};

		float offset = (x_s + 0.5f) - x_left;
		ss_interpolants_t it_current = {
			.z	 = it_left.z + it_gradient.z * offset,
			.q	 = it_left.q + it_gradient.q * offset,
			.uv_q  = vec2_add(it_left.uv_q, vec2_mulf(it_gradient.uv_q, offset)),
			.col_q = vec4_add(it_left.col_q, vec4_mulf(it_gradient.col_q, offset))
		};
		
		rgba_t *screen_ptr = screen_buffer + screen_ppr * y + x_s;
		uint16_t *depth_ptr = depth_buffer + screen_size.x * y + x_s;
		int32_t line_len = x_e - x_s;
		for (int32_t i = 0; i <= line_len; i++) {
			float depth_f = clamp(it_current.z * 0.5f + depth_bias, 0.0f, 1.0f);
			uint32_t depth = (uint32_t)(depth_f * DEPTH_SCALE + 0.5f);
			bool depth_pass = !depth_test_enabled ||
				(depth_clear_only
					? depth_ptr[i] == 0xFFFFu
					: depth <= (uint32_t)depth_ptr[i]);
			if (depth_pass && it_current.q > 1e-6f) {
				float iq = fast_rcp(it_current.q);

				vec2_t uv = vec2_mulf(it_current.uv_q, iq);
				int32_t tx = min((uint32_t)uv.x, t.texture->size.x - 1);
				int32_t ty = min((uint32_t)uv.y, t.texture->size.y - 1);
				rgba_t texel = t.texture->pixels[ty * t.texture->size.x + tx];
				
				if (texel.a > 0) {
					vec4_t c  = is_flat ? t.verts[0].color : vec4_mulf(it_current.col_q, iq);
					rgba_t color = {
						.r = (uint8_t)(texel.r * c.x),
						.g = (uint8_t)(texel.g * c.y),
						.b = (uint8_t)(texel.b * c.z),
						.a = (uint8_t)(texel.a * c.w + 0.5)
					};

					screen_ptr[i] = blend_mode == RENDER_BLEND_LIGHTER
						? color_add(screen_ptr[i], color)
						: color.a == 255 
							? color 
							: color_mix(screen_ptr[i], color);

					if (depth_write_enabled) {
						depth_ptr[i] = (uint16_t)depth;
					}
				}
			}
			it_current.z += it_gradient.z;
			it_current.q += it_gradient.q;
			it_current.uv_q = vec2_add(it_current.uv_q, it_gradient.uv_q);
			it_current.col_q = vec4_add(it_current.col_q, it_gradient.col_q);
		}
	}
}
