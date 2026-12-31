// SPDX-License-Identifier: Apache-2.0
// libkvgpu: buffers, textures, command lists and tiling for the kvgpu
// hardware. Not thread safe.
#ifndef KVGPU_KVGPU_H
#define KVGPU_KVGPU_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "effects.h"
#include "screen.h"

namespace kvgpu {

// Memory visible to the CPU and the GPU, aligned to 4096 bytes.
struct Buffer
{
	uint8_t* cpu = nullptr;
	uint64_t gpu = 0;
	size_t size = 0;
	uint32_t handle = 0;
};

const int kCounters = 15; // PERF_CYCLES to PERF_AXI_WRITE

// Where command lists go: the software models, the simulated RTL or the board.
class Backend
{
public:
	virtual ~Backend() {}
	// cpu_reads: with the CPU cache, for memory that the CPU reads back. All
	// other memory is fast to write in order and slow to read.
	virtual bool allocate(size_t bytes, Buffer& out, bool cpu_reads = false) = 0;
	// For memory with cpu_reads: before the CPU reads what the GPU wrote (waits
	// for it), and after the CPU wrote what the GPU will read.
	virtual void begin_read(const Buffer&, size_t /*offset*/, size_t /*bytes*/) {}
	virtual void end_write(const Buffer&, size_t /*offset*/, size_t /*bytes*/) {}
	virtual void release(const Buffer& buffer) = 0;
	// Queues a list of packets and returns its fence, 0 after an error. The
	// words are copied.
	virtual uint32_t submit(const uint32_t* words, size_t count) = 0;
	virtual bool wait(uint32_t fence) = 0;
	// A dma-buf file for the display controller, the caller closes it. -1: not
	// possible with this backend.
	virtual int share(const Buffer&) { return -1; }
	virtual uint32_t read_register(uint32_t offset) = 0;
	// The kCounters registers from PERF_CYCLES on, without waiting.
	virtual void read_counters(uint32_t* values);
	virtual void clear_counters() = 0;
	virtual std::string error() const = 0;
};
// "model" (exact), "ref" (double precision), "dry" (draws nothing),
// "verilator" or "drm". Null when
// the backend is not part of this build or no device answers.
std::unique_ptr<Backend> create_backend(const std::string& name, size_t memory_bytes = 256u << 20);

struct TextureDesc
{
	int format = 0; // KVGPU_FORMAT_*
	int width = 0, height = 0, levels = 1;
	bool cube = false;
};
struct Texture
{
	TextureDesc desc;
	Buffer memory;
	uint32_t level_offset[12] = {}; // 64-byte units
	uint32_t face_stride = 0;       // 64-byte units
	uint32_t depth_offset = 0;      // render targets: depth plane, 64-byte units
	bool target = false;
	std::unique_ptr<Image> image; // level 0 for the CPU, see Context::image()
};
size_t level_bytes(const TextureDesc& desc, int level); // of one face, in the caller's layout

struct Rect { int x = 0, y = 0, w = 0, h = 0; };
struct Sampler { bool clamp_u = false, clamp_v = false, nearest = false, mipmaps = false; };

// Everything a draw needs, in natural units. Matrices are rows for column
// vectors.
struct Draw
{
	float clip[16];      // object to clip space, OpenGL depth range
	float light[12];     // object to light space: light at 0, radius 1. SKY: texcoord to direction
	float normal[9];     // object to light space, for normals
	float fog_row[4];    // object position to fog coordinate
	float uv[8];
	Rect viewport, scissor; // target pixels, y down
	int cull = 0, compare = 0, blend = 0;
	bool depth_test = false, depth_write = false;
	unsigned color_mask = 15;
	bool offset = false;
	float offset_units = 0, offset_slope = 0;

	int mode = 0, mix = 0;
	bool vertex_color = true, light_on = false, spot = false, fog = false, gamma = false, dither = false;
	bool kill_tex0 = false, kill_tex1 = false, kill_alpha = false, emission_on = false, opaque = false;
	int radial_bank = 0, spot_bank = 0, fog_bank = 0;
	float color[4] = { 1, 1, 1, 1 };
	float ambient[3] = {}, light_color[3] = {}, spot_axis[3] = { 0, 0, 1 }, spot_cos = 0, fog_color[3] = {};
	float emission = 0, opacity = 1, coverage = 1;

	Texture* texture[2] = {};
	Sampler sampler[2];

	uint64_t vertices = 0, indices = 0; // GPU addresses, multiples of 64
	uint32_t vertex_count = 0, index_count = 0;
	bool covers_target = false; // replaces every pixel: the first draw of a picture then needs no clear
	Draw();
};

// 256 linear segments through f(i / 256), f within 0..1.
struct Table
{
	std::vector<uint32_t> words;
	uint64_t id = 0; // equal for equal contents, never 0 in a table from make_table
};
Table make_table(const std::function<double(double)>& f);

// The state words of a draw without tile and target. words has 128 entries.
void encode_draw(const Draw& draw, uint32_t* words);

struct Statistics
{
	uint64_t commands = 0; // words sent
	uint64_t draws = 0, state_words = 0, loads = 0, stores = 0;
	uint64_t gpu_wait_us = 0, screen_wait_us = 0; // time in which the CPU could do nothing else
};

class Context
{
public:
	Context(Backend& backend, int display_width, int display_height);
	~Context();

	// levels: face-major, each in rows of pixels (RGBA8) or blocks; null
	// entries stay undefined. Null result: no memory.
	Texture* create_texture(const TextureDesc& desc, const void* const* levels, bool target = false);
	void update_texture(Texture* texture, int level, const Rect& rect, const void* rgba, int pitch);
	void read_texture(const Texture* texture, const Rect& rect, void* rgba, int pitch); // level 0 of RGBA8
	void destroy_texture(Texture* texture);
	// Level 0 of a texture as pixels, decoded once.
	const Image* image(Texture* texture);
	// Applies full screen effects to a finished target. The result has the
	// same size and stays valid until the next call. curved: the result already
	// went through parameters.curve, which only the sepia tone does.
	const Texture* apply_effects(const Texture* scene, const EffectParameters& parameters, bool& curved);
	Buffer create_buffer(const void* data, size_t bytes);
	void destroy_buffer(const Buffer& buffer);
	// Memory for this frame only.
	uint64_t stream(const void* data, size_t bytes);

	void set_table(int table, int bank, const Table& entries);
	// null: the display. A new picture for the display starts out black.
	void set_target(Texture* target);
	void clear(const Rect& rect, const float* color, bool depth, float depth_value);
	void draw(const Draw& draw);

	// Sends what was recorded so far. present() also makes the new picture
	// the displayed one.
	bool flush();
	bool present();
	// From now on present() also shows the picture on this monitor, without
	// copying it. False: the backend's memory can't be shown.
	bool set_screen(std::unique_ptr<Screen> screen);
	Screen* screen() const { return screen_.get(); }
	bool wait_idle();
	const Buffer& displayed() const { return display_[shown_]; }
	// Waits for the picture. Rows of display_stride() bytes, R G B A.
	const uint8_t* displayed_pixels();
	int display_stride() const { return stride_; }
	int width() const { return width_; }
	int height() const { return height_; }
	// Lists of the last flush, for tests and captures.
	const std::vector<uint32_t>& last_commands() const { return last_; }
	const Statistics& statistics() const { return statistics_; }

private:
	struct Stream { Buffer memory; size_t used = 0; uint32_t fence = 0; std::vector<Buffer> retired; };
	bool wait_gpu(uint32_t fence);
	bool wait_screen(int picture);
	int drawn() const { return (shown_ + 1) % kPictures; } // where the next picture goes
	void emit_state(const uint32_t* words, uint64_t mask_low, uint64_t mask_high);
	void begin_target();
	void define_display(bool covered);
	void end_target();
	void replay_display();
	Texture* effect_target(int which, const TextureDesc& size);
	void draw_effect(const Texture* from, Texture* to, const EffectParameters& parameters, bool on_grid, bool tone);
	void set_tile(int x, int y, int w, int h);
	void set_words(int first, const uint32_t* words, int count);
	std::vector<uint32_t>& list() { return target_ ? commands_ : display_list_; }

	Backend& backend_;
	std::unique_ptr<Screen> screen_;
	int width_, height_, stride_;
	// One on the monitor, one that waits for it or replaces it next, and one for
	// the GPU to draw. With only two the GPU would have to wait for the monitor.
	static const int kPictures = 3;
	Buffer display_[kPictures];
	int shown_ = 0;
	Texture* target_ = nullptr;
	bool loaded_ = false;          // the tile holds the current target
	bool display_drawn_ = false;
	bool display_undefined_ = false; // nothing covers the new picture yet
	std::vector<uint32_t> commands_, display_list_, last_;
	uint32_t shadow_[128];
	uint64_t known_[2] = {};       // which shadow words the GPU has
	uint64_t tables_[4][4] = {}; // the ids of what the GPU holds
	Stream streams_[3];
	std::unique_ptr<EffectGrid> grid_;
	std::vector<EffectGrid::Vertex> grid_vertices_;
	Buffer grid_indices_;
	uint32_t grid_count_ = 0;
	Texture* effect_[2] = {};
	int current_stream_ = 0;
	uint32_t last_fence_ = 0;
	std::vector<std::pair<uint32_t, Buffer>> garbage_;
	Statistics statistics_;
};

} // namespace kvgpu
#endif
