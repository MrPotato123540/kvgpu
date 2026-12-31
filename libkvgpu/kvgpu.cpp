// SPDX-License-Identifier: Apache-2.0
#include "kvgpu.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "../model/kvmodel.h"
#include "../spec/gen/kvgpu_regs.h"

namespace kvgpu {

namespace {

uint32_t bits(float v) { uint32_t r; memcpy(&r, &v, 4); return r; }
uint32_t unsigned_fixed(double v, int frac, int width)
{
	const double limit = std::ldexp(1.0, width) - 1;
	v = std::floor(v * std::ldexp(1.0, frac) + 0.5);
	return static_cast<uint32_t>(v > 0 ? std::min(v, limit) : 0); // NaN gives 0
}
uint32_t signed_fixed(double v, int frac, int width)
{
	const double limit = std::ldexp(1.0, width - 1);
	v = std::max(-limit, std::min(limit - 1, std::floor(v * std::ldexp(1.0, frac) + 0.5)));
	return static_cast<uint32_t>(static_cast<int32_t>(v)) & ((1u << width) - 1);
}
uint32_t pair(uint32_t low, uint32_t high) { return low | (high << 16); }
size_t align_up(size_t v, size_t a) { return (v + a - 1) / a * a; }

int level_size(int full, int level) { return std::max(1, full >> level); }
size_t block_bytes(int format) { return format == KVGPU_FORMAT_RGBA8 ? 64 : format == KVGPU_FORMAT_BC1 ? 8 : 16; }
size_t stored_bytes(const TextureDesc& desc, int level)
{
	return static_cast<size_t>((level_size(desc.width, level) + 3) / 4) * ((level_size(desc.height, level) + 3) / 4) * block_bytes(desc.format);
}
int levels_log2(int v) { int n = 0; while(v >>= 1) ++n; return n; }

// Adds the time that a call takes to a sum of microseconds.
class Stopwatch
{
public:
	explicit Stopwatch(uint64_t& sum) : sum_(sum), start_(std::chrono::steady_clock::now()) {}
	~Stopwatch()
	{
		sum_ += static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start_).count());
	}
	Stopwatch(const Stopwatch&) = delete;
	Stopwatch& operator=(const Stopwatch&) = delete;

private:
	uint64_t& sum_;
	const std::chrono::steady_clock::time_point start_;
};

const int kTileWidth = 640, kTileHeight = 360;

} // namespace

void Backend::read_counters(uint32_t* values)
{
	for(int i = 0; i < kCounters; ++i) values[i] = read_register(static_cast<uint32_t>(KVGPU_REG_PERF_CYCLES + 4 * i));
}

Draw::Draw()
{
	memset(clip, 0, sizeof(clip));
	memset(light, 0, sizeof(light));
	memset(normal, 0, sizeof(normal));
	memset(fog_row, 0, sizeof(fog_row));
	memset(uv, 0, sizeof(uv));
	for(int i = 0; i < 4; ++i) clip[5 * i] = 1;
	for(int i = 0; i < 3; ++i) { light[5 * i] = 1; normal[4 * i] = 1; }
	uv[0] = uv[5] = 1;
}

size_t level_bytes(const TextureDesc& desc, int level)
{
	if(desc.format == KVGPU_FORMAT_RGBA8) return static_cast<size_t>(level_size(desc.width, level)) * level_size(desc.height, level) * 4;
	return stored_bytes(desc, level);
}

Table make_table(const std::function<double(double)>& f)
{
	int value[257];
	for(int i = 0; i <= 256; ++i)
	{
		const double v = std::max(0.0, std::min(1.0, f(i / 256.0)));
		value[i] = static_cast<int>(std::floor(v * 65535 + 0.5));
	}
	Table t(256);
	for(int i = 0; i < 256; ++i)
	{
		const int step = std::max(-32768, std::min(32767, value[i + 1] - value[i]));
		t[i] = static_cast<uint32_t>(value[i]) | (static_cast<uint32_t>(step & 0xffff) << 16);
	}
	return t;
}

//-----------------------------------------------------------------------
// State words
//-----------------------------------------------------------------------

namespace {

struct Mask // of state words
{
	uint64_t bits[2] = {};
	void add(int first, int count) { for(int i = first; i < first + count; ++i) bits[i >> 6] |= 1ull << (i & 63); }
	bool has(int i) const { return (bits[i >> 6] >> (i & 63)) & 1; }
};

Mask encode(const Draw& d, uint32_t* w)
{
	Mask m;
	auto floats = [&](int first, const float* v, int count) { for(int i = 0; i < count; ++i) w[first + i] = bits(v[i]); m.add(first, count); };
	auto word = [&](int index, uint32_t v) { w[index] = v; m.add(index, 1); };

	word(KVGPU_ST_VERTEX_BASE, static_cast<uint32_t>(d.vertices >> 6));
	word(KVGPU_ST_INDEX_BASE, static_cast<uint32_t>(d.indices >> 6));
	word(KVGPU_ST_VERTEX_COUNT, d.vertex_count);
	const int x0 = std::max(0, d.scissor.x), y0 = std::max(0, d.scissor.y);
	word(KVGPU_ST_SCISSOR_MIN, pair(static_cast<uint32_t>(x0), static_cast<uint32_t>(y0)));
	word(KVGPU_ST_SCISSOR_MAX, pair(static_cast<uint32_t>(std::min(4095, std::max(x0, d.scissor.x + d.scissor.w))),
		static_cast<uint32_t>(std::min(4095, std::max(y0, d.scissor.y + d.scissor.h)))));
	const float viewport[4] = { d.viewport.w * 0.5f, d.viewport.x + d.viewport.w * 0.5f, d.viewport.h * -0.5f, d.viewport.y + d.viewport.h * 0.5f };
	floats(KVGPU_ST_VIEWPORT, viewport, 4);
	floats(KVGPU_ST_MATRIX_CLIP, d.clip, 16);
	if(d.light_on || d.mode == KVGPU_MODE_SKY) floats(KVGPU_ST_MATRIX_LIGHT, d.light, 12);
	if(d.light_on) floats(KVGPU_ST_MATRIX_NORMAL, d.normal, 9);
	if(d.fog) floats(KVGPU_ST_FOG_ROW, d.fog_row, 4);
	if(d.texture[0] || d.texture[1]) floats(KVGPU_ST_MATRIX_UV, d.uv, 8);
	if(d.offset) { word(KVGPU_ST_OFFSET_UNITS, bits(d.offset_units)); word(KVGPU_ST_OFFSET_SLOPE, bits(d.offset_slope)); }
	word(KVGPU_ST_RASTER, static_cast<uint32_t>(d.cull) << KVGPU_RASTER_CULL_SHIFT | static_cast<uint32_t>(d.depth_test) << KVGPU_RASTER_DEPTH_TEST_SHIFT |
		static_cast<uint32_t>(d.depth_test && d.depth_write) << KVGPU_RASTER_DEPTH_WRITE_SHIFT | static_cast<uint32_t>(d.compare) << KVGPU_RASTER_COMPARE_SHIFT |
		static_cast<uint32_t>(d.blend) << KVGPU_RASTER_BLEND_SHIFT | d.color_mask << KVGPU_RASTER_COLOR_MASK_SHIFT |
		static_cast<uint32_t>(d.offset) << KVGPU_RASTER_OFFSET_SHIFT);
	uint32_t shade = static_cast<uint32_t>(d.mode) << KVGPU_SHADE_MODE_SHIFT | static_cast<uint32_t>(d.mix) << KVGPU_SHADE_MIX_SHIFT |
		static_cast<uint32_t>(d.radial_bank) << KVGPU_SHADE_RADIAL_BANK_SHIFT | static_cast<uint32_t>(d.spot_bank) << KVGPU_SHADE_SPOT_BANK_SHIFT |
		static_cast<uint32_t>(d.fog_bank) << KVGPU_SHADE_FOG_BANK_SHIFT;
	const struct { bool on; int shift; } options[] = {
		{ d.texture[0] != nullptr, KVGPU_SHADE_TEX0_SHIFT }, { d.texture[1] != nullptr, KVGPU_SHADE_TEX1_SHIFT },
		{ d.vertex_color, KVGPU_SHADE_VERTEX_COLOR_SHIFT }, { d.light_on, KVGPU_SHADE_LIGHT_SHIFT }, { d.spot, KVGPU_SHADE_SPOT_SHIFT },
		{ d.fog, KVGPU_SHADE_FOG_SHIFT }, { d.gamma, KVGPU_SHADE_GAMMA_SHIFT }, { d.dither, KVGPU_SHADE_DITHER_SHIFT },
		{ d.kill_tex0, KVGPU_SHADE_KILL_TEX0_SHIFT }, { d.kill_tex1, KVGPU_SHADE_KILL_TEX1_SHIFT }, { d.kill_alpha, KVGPU_SHADE_KILL_ALPHA_SHIFT },
		{ d.emission_on, KVGPU_SHADE_EMISSION_SHIFT }, { d.opaque, KVGPU_SHADE_OPAQUE_SHIFT } };
	for(const auto& o : options) shade |= static_cast<uint32_t>(o.on) << o.shift;
	word(KVGPU_ST_SHADE, shade);

	auto color = [&](int index, const float* v, int count, int frac, int width) {
		uint32_t f[4] = {};
		for(int i = 0; i < count; ++i) f[i] = unsigned_fixed(v[i], frac, width);
		word(index, pair(f[0], f[1]));
		word(index + 1, pair(f[2], f[3]));
	};
	if(!d.vertex_color) color(KVGPU_ST_COLOR, d.color, 4, 12, 15);
	if(d.mode == KVGPU_MODE_LIT) color(KVGPU_ST_AMBIENT, d.ambient, 3, 12, 16);
	if(d.light_on) color(KVGPU_ST_LIGHT, d.light_color, 3, 12, 16);
	if(d.light_on && d.spot)
	{
		for(int i = 0; i < 3; ++i) word(KVGPU_ST_SPOT_AXIS + i, signed_fixed(d.spot_axis[i], 16, 18));
		word(KVGPU_ST_SPOT_COS, signed_fixed(d.spot_cos, 16, 18));
		word(KVGPU_ST_SPOT_SCALE, unsigned_fixed(1.0 / std::max(1.0 - d.spot_cos, 1e-4), 10, 24));
	}
	if(d.fog && d.mode == KVGPU_MODE_LIT)
	{
		const float limited[3] = { std::min(d.fog_color[0], 1.0f), std::min(d.fog_color[1], 1.0f), std::min(d.fog_color[2], 1.0f) };
		color(KVGPU_ST_FOG_COLOR, limited, 3, 12, 13);
	}
	else if(d.mode == KVGPU_MODE_LIT) { word(KVGPU_ST_FOG_COLOR, 0); word(KVGPU_ST_FOG_COLOR + 1, 0); }
	if(d.emission_on) word(KVGPU_ST_EMISSION, unsigned_fixed(d.emission, 12, 16));
	if(d.mode == KVGPU_MODE_BLEND) word(KVGPU_ST_OPACITY, unsigned_fixed(std::min(d.opacity, 1.0f), 12, 13));
	if(d.dither) word(KVGPU_ST_COVERAGE, unsigned_fixed(d.coverage, 24, 24));

	const Texture* reference = d.texture[0];
	for(int unit = 0; unit < 2; ++unit)
	{
		const Texture* t = d.texture[unit];
		if(t == nullptr)
		{
			// The mip level of unit 1 is computed from the size of unit 0.
			if(unit == 0 && d.texture[1])
				word(KVGPU_ST_TEX0_SIZE, static_cast<uint32_t>(d.texture[1]->desc.width - 1) | static_cast<uint32_t>(d.texture[1]->desc.height - 1) << KVGPU_TEX0_SIZE_H_SHIFT);
			continue;
		}
		if(reference == nullptr) reference = t;
		const Sampler& s = d.sampler[unit];
		const int levels = s.mipmaps ? t->desc.levels : 1;
		word(unit ? KVGPU_ST_TEX1_BASE : KVGPU_ST_TEX0_BASE, static_cast<uint32_t>(t->memory.gpu >> 6));
		word(unit ? KVGPU_ST_TEX1_SIZE : KVGPU_ST_TEX0_SIZE, static_cast<uint32_t>(t->desc.width - 1) | static_cast<uint32_t>(t->desc.height - 1) << KVGPU_TEX0_SIZE_H_SHIFT |
			static_cast<uint32_t>(levels - 1) << KVGPU_TEX0_SIZE_LEVELS_SHIFT);
		const double ratio = std::max(static_cast<double>(t->desc.width) / reference->desc.width, static_cast<double>(t->desc.height) / reference->desc.height);
		const uint32_t bias = signed_fixed(std::max(-4.0, std::min(3.9, std::log2(ratio))), 3, 6);
		word(unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE, static_cast<uint32_t>(t->desc.format) | static_cast<uint32_t>(s.clamp_u) << KVGPU_TEX0_MODE_CLAMP_U_SHIFT |
			static_cast<uint32_t>(s.clamp_v) << KVGPU_TEX0_MODE_CLAMP_V_SHIFT | static_cast<uint32_t>(s.nearest) << KVGPU_TEX0_MODE_NEAREST_SHIFT |
			static_cast<uint32_t>(t->desc.cube) << KVGPU_TEX0_MODE_CUBE_SHIFT | bias << KVGPU_TEX0_MODE_LOD_BIAS_SHIFT);
		if(t->desc.cube) word(KVGPU_ST_TEX0_FACE, t->face_stride);
		for(int i = 0; i < levels; ++i) word((unit ? KVGPU_ST_TEX1_LEVEL : KVGPU_ST_TEX0_LEVEL) + i, t->level_offset[i]);
	}
	return m;
}

} // namespace

void encode_draw(const Draw& draw, uint32_t* words)
{
	memset(words, 0, KVGPU_STATE_WORDS * 4);
	encode(draw, words);
}

//-----------------------------------------------------------------------
// Context: memory
//-----------------------------------------------------------------------

Context::Context(Backend& backend, int display_width, int display_height) : backend_(backend), width_(display_width),
	height_(display_height), stride_(display_width * 4)
{
	memset(shadow_, 0, sizeof(shadow_));
	for(Buffer& b : display_)
	{
		if(!backend_.allocate(static_cast<size_t>(stride_) * height_, b, true)) continue;
		memset(b.cpu, 0, b.size);
		backend_.end_write(b, 0, b.size);
	}
	for(Stream& s : streams_) backend_.allocate(4u << 20, s.memory);
}

Context::~Context()
{
	destroy_texture(effect_);
	wait_idle();
	screen_.reset();
	for(Buffer& b : display_) backend_.release(b);
	for(Stream& s : streams_)
	{
		backend_.release(s.memory);
		for(Buffer& b : s.retired) backend_.release(b);
	}
	for(auto& g : garbage_) backend_.release(g.second);
}

namespace {

// Copy pixels between rows and the 4x4 blocks of an RGBA8 texture level.
void copy_pixels(uint8_t* blocks, int blocks_per_row, const Rect& r, uint8_t* rows, int pitch, bool to_blocks)
{
	for(int y = 0; y < r.h; ++y)
		for(int x = 0; x < r.w;)
		{
			const int px = r.x + x, py = r.y + y, n = std::min(4 - (px & 3), r.w - x);
			uint8_t* b = blocks + (static_cast<size_t>(py >> 2) * blocks_per_row + (px >> 2)) * 64 + ((py & 3) * 4 + (px & 3)) * 4;
			uint8_t* p = rows + static_cast<ptrdiff_t>(y) * pitch + x * 4;
			memcpy(to_blocks ? b : p, to_blocks ? p : b, static_cast<size_t>(n) * 4);
			x += n;
		}
}

} // namespace

Texture* Context::create_texture(const TextureDesc& desc, const void* const* levels, bool target)
{
	std::unique_ptr<Texture> t(new Texture);
	t->desc = desc;
	t->desc.levels = std::min({ desc.levels, 12, levels_log2(std::max(desc.width, desc.height)) + 1 });
	t->target = target;
	size_t face = 0;
	for(int i = 0; i < t->desc.levels; ++i)
	{
		t->level_offset[i] = static_cast<uint32_t>(face >> 6);
		face += align_up(stored_bytes(desc, i), 64);
	}
	t->face_stride = static_cast<uint32_t>(face >> 6);
	const int faces = desc.cube ? 6 : 1;
	t->depth_offset = static_cast<uint32_t>(face * faces >> 6);
	if(!backend_.allocate(face * faces * (target ? 2 : 1), t->memory, target)) return nullptr;
	for(int f = 0; f < faces && levels; ++f)
		for(int i = 0; i < t->desc.levels; ++i)
		{
			const uint8_t* source = static_cast<const uint8_t*>(levels[f * desc.levels + i]);
			if(!source) continue;
			uint8_t* out = t->memory.cpu + f * face + t->level_offset[i] * 64u;
			const Rect all{ 0, 0, level_size(desc.width, i), level_size(desc.height, i) };
			if(desc.format == KVGPU_FORMAT_RGBA8) copy_pixels(out, (all.w + 3) / 4, all, const_cast<uint8_t*>(source), all.w * 4, true);
			else memcpy(out, source, stored_bytes(desc, i));
		}
	if(target && levels) backend_.end_write(t->memory, 0, face * faces);
	return t.release();
}

void Context::update_texture(Texture* t, int level, const Rect& rect, const void* rgba, int pitch)
{
	if(t->desc.format != KVGPU_FORMAT_RGBA8) return;
	t->image.reset();
	// The GPU may still read the old picture.
	flush();
	wait_idle();
	const int blocks = (level_size(t->desc.width, level) + 3) / 4;
	const size_t start = t->level_offset[level] * 64u, row = static_cast<size_t>(blocks) * 64;
	const size_t first = static_cast<size_t>(rect.y / 4) * row, last = static_cast<size_t>((rect.y + rect.h + 3) / 4) * row;
	if(t->target) backend_.begin_read(t->memory, start + first, last - first); // the rest of its cache lines
	copy_pixels(t->memory.cpu + start, blocks, rect, const_cast<uint8_t*>(static_cast<const uint8_t*>(rgba)), pitch, true);
	if(t->target) backend_.end_write(t->memory, start + first, last - first);
}

void Context::read_texture(const Texture* t, const Rect& rect, void* rgba, int pitch)
{
	flush();
	wait_idle();
	const size_t row = static_cast<size_t>((t->desc.width + 3) / 4) * 64;
	if(t->target) backend_.begin_read(t->memory, static_cast<size_t>(rect.y / 4) * row, static_cast<size_t>((rect.y + rect.h + 3) / 4 - rect.y / 4) * row);
	copy_pixels(t->memory.cpu, (t->desc.width + 3) / 4, rect, static_cast<uint8_t*>(rgba), pitch, false);
}

void Context::destroy_texture(Texture* t)
{
	if(!t) return;
	if(t == effect_) effect_ = nullptr;
	if(t == target_) set_target(nullptr);
	flush();
	garbage_.push_back(std::make_pair(last_fence_, t->memory));
	delete t;
}

const Image* Context::image(Texture* t)
{
	if(t == nullptr) return nullptr;
	if(t->image && !t->target) return t->image.get();
	t->image.reset(new Image);
	Image& m = *t->image;
	m.width = t->desc.width;
	m.height = t->desc.height;
	m.rgba.resize(static_cast<size_t>(m.width) * m.height * 4);
	if(t->desc.format == KVGPU_FORMAT_RGBA8) { read_texture(t, Rect{ 0, 0, m.width, m.height }, &m.rgba[0], m.width * 4); return &m; }
	for(int y = 0; y < m.height; y += 4)
		for(int x = 0; x < m.width; x += 4)
		{
			uint8_t texels[16][4];
			kv::decode_block(t->desc.format, t->memory.cpu + (static_cast<size_t>(y >> 2) * ((m.width + 3) >> 2) + (x >> 2)) * block_bytes(t->desc.format), texels);
			for(int row = 0; row < std::min(4, m.height - y); ++row)
				memcpy(&m.rgba[(static_cast<size_t>(y + row) * m.width + x) * 4], texels[row * 4], static_cast<size_t>(std::min(4, m.width - x)) * 4);
		}
	return &m;
}

Texture* Context::apply_effects(const Texture* scene, const EffectParameters& parameters)
{
	const int w = scene->desc.width, h = scene->desc.height;
	std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
	read_texture(scene, Rect{ 0, 0, w, h }, &pixels[0], w * 4); // also waits for users of the last result
	if(effect_ && (effect_->desc.width != w || effect_->desc.height != h)) destroy_texture(effect_);
	if(!effect_)
	{
		TextureDesc desc;
		desc.format = KVGPU_FORMAT_RGBA8;
		desc.width = w;
		desc.height = h;
		effect_ = create_texture(desc, nullptr);
		if(!effect_) return nullptr;
	}
	EffectPlan(w, h, parameters).run(&pixels[0], w * 4, effect_->memory.cpu, 0, h);
	return effect_;
}

Buffer Context::create_buffer(const void* data, size_t bytes)
{
	Buffer b;
	if(backend_.allocate(bytes, b) && data) memcpy(b.cpu, data, bytes);
	return b;
}
void Context::destroy_buffer(const Buffer& buffer)
{
	flush();
	garbage_.push_back(std::make_pair(last_fence_, buffer));
}

uint64_t Context::stream(const void* data, size_t bytes)
{
	Stream& s = streams_[current_stream_];
	const size_t at = align_up(s.used, 64);
	if(at + bytes > s.memory.size)
	{
		Buffer larger;
		if(!backend_.allocate(std::max(s.memory.size * 2, align_up(bytes, 1u << 20)), larger)) return 0;
		s.retired.push_back(s.memory);
		s.memory = larger;
		s.used = 0;
		return stream(data, bytes);
	}
	memcpy(s.memory.cpu + at, data, bytes);
	s.used = at + bytes;
	return s.memory.gpu + at;
}

//-----------------------------------------------------------------------
// Context: commands
//-----------------------------------------------------------------------

void Context::set_words(int first, const uint32_t* words, int count)
{
	std::vector<uint32_t>& out = list();
	out.push_back(KVGPU_PKT_SET | static_cast<uint32_t>(first) << KVGPU_PKT_SET_START_SHIFT | static_cast<uint32_t>(count));
	out.insert(out.end(), words, words + count);
	for(int i = 0; i < count; ++i)
	{
		shadow_[first + i] = words[i];
		known_[(first + i) >> 6] |= 1ull << ((first + i) & 63);
	}
	statistics_.state_words += static_cast<uint64_t>(count);
}

// Sends the wanted words that differ from what the GPU holds.
void Context::emit_state(const uint32_t* words, uint64_t mask_low, uint64_t mask_high)
{
	const uint64_t mask[2] = { mask_low, mask_high };
	auto differs = [&](int i) {
		return ((mask[i >> 6] >> (i & 63)) & 1) && (!((known_[i >> 6] >> (i & 63)) & 1) || shadow_[i] != words[i]);
	};
	for(int i = 0; i < KVGPU_STATE_WORDS;)
	{
		if(!differs(i)) { ++i; continue; }
		int end = i + 1;
		while(end < KVGPU_STATE_WORDS && differs(end)) ++end;
		set_words(i, words + i, end - i);
		i = end;
	}
}

void Context::set_tile(int x, int y, int w, int h)
{
	const uint32_t words[2] = { pair(static_cast<uint32_t>(x), static_cast<uint32_t>(y)), pair(static_cast<uint32_t>(w), static_cast<uint32_t>(h)) };
	set_words(KVGPU_ST_TILE_POS, words, 2);
}

void Context::set_table(int table, int bank, const Table& entries)
{
	std::vector<uint32_t>& have = tables_[table];
	have.resize(1024, 0xffffffffu);
	const size_t first = static_cast<size_t>(bank) * 256;
	if(target_ == nullptr && display_list_.empty()) begin_target();
	if(std::equal(entries.begin(), entries.end(), have.begin() + static_cast<ptrdiff_t>(first))) return;
	std::copy(entries.begin(), entries.end(), have.begin() + static_cast<ptrdiff_t>(first));
	std::vector<uint32_t>& out = list();
	out.push_back(KVGPU_PKT_LUT | static_cast<uint32_t>(table) << KVGPU_PKT_LUT_TABLE_SHIFT | static_cast<uint32_t>(first) << KVGPU_PKT_LUT_START_SHIFT | 256u);
	out.insert(out.end(), entries.begin(), entries.end());
}

void Context::set_target(Texture* target)
{
	if(target == target_) return;
	end_target();
	target_ = target;
}

// Prepares the list of the current target before its first command.
void Context::begin_target()
{
	if(target_ == nullptr)
	{
		if(!display_list_.empty()) return;
		// Replayed once per tile, so it relies on nothing from outside.
		known_[0] = known_[1] = 0;
		for(auto& t : tables_) std::fill(t.begin(), t.end(), 0xffffffffu);
		display_list_.push_back(KVGPU_PKT_NOP);
		display_undefined_ = !display_drawn_;
		return;
	}
	if(loaded_) return;
	loaded_ = true;
	set_tile(0, 0, static_cast<int>(align_up(static_cast<size_t>(target_->desc.width), 8)), static_cast<int>(align_up(static_cast<size_t>(target_->desc.height), 4)));
	const uint32_t base = static_cast<uint32_t>(target_->memory.gpu >> 6);
	const uint32_t stride = static_cast<uint32_t>((target_->desc.width + 3) / 4 * 64);
	const uint32_t planes[4] = { base, stride, base + target_->depth_offset, stride };
	set_words(KVGPU_ST_COLOR_BASE, planes, 4);
	commands_.push_back(KVGPU_PKT_LOAD | 1u << KVGPU_PKT_LOAD_COLOR_SHIFT | 1u << KVGPU_PKT_LOAD_DEPTH_SHIFT);
	++statistics_.loads;
}

// The tile memory still holds another tile, so uncovered pixels need a color.
void Context::define_display(bool covered)
{
	if(target_ || !display_undefined_) return;
	display_undefined_ = false;
	const float black[4] = { 0, 0, 0, 1 };
	if(!covered) clear(Rect{ 0, 0, width_, height_ }, black, false, 1);
}

void Context::end_target()
{
	if(target_ == nullptr) { replay_display(); return; }
	if(!loaded_) return;
	commands_.push_back(KVGPU_PKT_STORE | 1u << KVGPU_PKT_STORE_COLOR_SHIFT | 1u << KVGPU_PKT_STORE_DEPTH_SHIFT);
	commands_.push_back(KVGPU_PKT_INVALIDATE);
	++statistics_.stores;
	loaded_ = false;
}

// Draws the display list once for each 640x360 tile of the display.
void Context::replay_display()
{
	if(display_list_.empty()) return;
	const uint64_t at = stream(&display_list_[0], display_list_.size() * 4);
	const uint32_t count = static_cast<uint32_t>(display_list_.size());
	statistics_.commands += count;
	display_list_.clear();
	Texture* const saved = target_;
	Texture anything;
	target_ = &anything; // set_words writes to commands_
	const uint32_t base = static_cast<uint32_t>(display_[1 - shown_].gpu >> 6);
	for(int y = 0; y < height_; y += kTileHeight)
		for(int x = 0; x < width_; x += kTileWidth)
		{
			set_tile(x, y, std::min(kTileWidth, width_ - x), std::min(kTileHeight, height_ - y));
			const uint32_t plane[2] = { base + static_cast<uint32_t>((static_cast<size_t>(y) * stride_ + static_cast<size_t>(x) * 4) >> 6), static_cast<uint32_t>(stride_) };
			set_words(KVGPU_ST_COLOR_BASE, plane, 2);
			const uint32_t linear = 1u << KVGPU_PKT_STORE_COLOR_SHIFT | 1u << KVGPU_PKT_STORE_LINEAR_SHIFT;
			if(display_drawn_) commands_.push_back(KVGPU_PKT_LOAD | linear);
			commands_.push_back(KVGPU_PKT_CALL | count);
			commands_.push_back(static_cast<uint32_t>(at >> 6));
			commands_.push_back(KVGPU_PKT_STORE | linear);
			++statistics_.stores;
		}
	target_ = saved;
	display_drawn_ = true;
	known_[0] = known_[1] = 0;
}

void Context::clear(const Rect& rect, const float* color, bool depth, float depth_value)
{
	// Clearing everything makes loading the old picture pointless.
	const bool everything = target_ && !loaded_ && color && depth && rect.x <= 0 && rect.y <= 0 &&
		rect.x + rect.w >= target_->desc.width && rect.y + rect.h >= target_->desc.height;
	begin_target();
	if(everything) { commands_.pop_back(); --statistics_.loads; }
	define_display(color && rect.x <= 0 && rect.y <= 0 && rect.x + rect.w >= width_ && rect.y + rect.h >= height_);
	uint32_t w[KVGPU_STATE_WORDS] = {};
	Mask m;
	m.add(KVGPU_ST_SCISSOR_MIN, 2);
	const int x0 = std::max(0, rect.x), y0 = std::max(0, rect.y);
	w[KVGPU_ST_SCISSOR_MIN] = pair(static_cast<uint32_t>(x0), static_cast<uint32_t>(y0));
	w[KVGPU_ST_SCISSOR_MAX] = pair(static_cast<uint32_t>(std::max(x0, rect.x + rect.w)), static_cast<uint32_t>(std::max(y0, rect.y + rect.h)));
	if(everything) w[KVGPU_ST_SCISSOR_MAX] = pair(4095, 4095); // with the padding
	if(color)
	{
		m.add(KVGPU_ST_CLEAR_COLOR, 1);
		for(int i = 0; i < 4; ++i) w[KVGPU_ST_CLEAR_COLOR] |= std::min(255u, unsigned_fixed(color[i] * 255.0, 0, 8)) << (8 * i);
	}
	if(depth) { m.add(KVGPU_ST_CLEAR_DEPTH, 1); w[KVGPU_ST_CLEAR_DEPTH] = unsigned_fixed(depth_value, 24, 24); }
	emit_state(w, m.bits[0], m.bits[1]);
	list().push_back(KVGPU_PKT_CLEAR | static_cast<uint32_t>(color != nullptr) << KVGPU_PKT_CLEAR_COLOR_SHIFT | static_cast<uint32_t>(depth) << KVGPU_PKT_CLEAR_DEPTH_SHIFT);
}

void Context::draw(const Draw& d)
{
	if(d.index_count < 3 || d.scissor.w <= 0 || d.scissor.h <= 0) return;
	begin_target();
	define_display(d.covers_target);
	uint32_t w[KVGPU_STATE_WORDS];
	const Mask m = encode(d, w);
	emit_state(w, m.bits[0], m.bits[1]);
	list().push_back(KVGPU_PKT_DRAW | (d.index_count / 3 * 3));
	++statistics_.draws;
}

bool Context::wait_gpu(uint32_t fence)
{
	const Stopwatch watch(statistics_.gpu_wait_us);
	return backend_.wait(fence);
}

bool Context::wait_screen()
{
	const Stopwatch watch(statistics_.screen_wait_us);
	return screen_->wait();
}

bool Context::flush()
{
	end_target();
	if(commands_.empty()) return true;
	commands_.insert(commands_.begin(), KVGPU_PKT_INVALIDATE); // the CPU may have written textures
	statistics_.commands += commands_.size();
	// Two pictures: until the last change has happened, the one that these
	// commands draw is still on the monitor.
	if(screen_) wait_screen();
	const uint32_t fence = backend_.submit(&commands_[0], commands_.size());
	last_.swap(commands_);
	commands_.clear();
	known_[0] = known_[1] = 0;
	if(fence) last_fence_ = streams_[current_stream_].fence = fence;
	return fence != 0;
}

const uint8_t* Context::displayed_pixels()
{
	wait_idle();
	const Buffer& b = displayed();
	backend_.begin_read(b, 0, b.size);
	return b.cpu;
}

bool Context::set_screen(std::unique_ptr<Screen> screen)
{
	screen_.reset();
	const int files[2] = { backend_.share(display_[0]), backend_.share(display_[1]) };
	const bool ok = screen->attach(files, stride_);
	if(ok) screen_ = std::move(screen);
	return ok;
}

bool Context::present()
{
	bool ok = flush();
	shown_ = 1 - shown_;
	if(screen_ && !screen_->show(shown_)) ok = false;
	display_drawn_ = false;
	// Keep the CPU at most two frames ahead.
	current_stream_ = (current_stream_ + 1) % 3;
	Stream& s = streams_[current_stream_];
	if(s.fence) wait_gpu(s.fence);
	s.used = 0;
	for(Buffer& b : s.retired) backend_.release(b);
	s.retired.clear();
	return ok;
}

bool Context::wait_idle()
{
	const bool ok = last_fence_ == 0 || wait_gpu(last_fence_);
	for(auto& g : garbage_) backend_.release(g.second);
	garbage_.clear();
	return ok;
}

} // namespace kvgpu
