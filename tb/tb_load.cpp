// SPDX-License-Identifier: Apache-2.0
// How many clocks a frame of a given weight takes: random quads with chosen
// totals of draws, vertices, triangles and pixels, drawn by the RTL. The
// weights below are the counts that the report of a real play session gives
// (KVGPU_REPORT); nothing of the game itself is used.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../libkvgpu/tests/scenes.cpp"
#include "rtl_gpu.h"

namespace kvgpu {
namespace {

struct Load
{
	const char* name;
	int solid_draws, blended_draws;
	int triangles;        // read, all draws
	double vertices;      // transformed per triangle
	double drawn;         // part of the triangles that reaches the rasteriser
	int solid_shaded, solid_hidden, blended; // pixels of the 640x360 scene
	int layers;           // full pictures drawn on the display
};
const Load kLoads[] = {
	{ "tour, mean", 165, 98, 59000, 1.37, 0.24, 310000, 390000, 90000, 2 },
	{ "tour, heavy", 430, 200, 127000, 1.36, 0.24, 500000, 620000, 175000, 2 },
	{ "played, mean", 166, 114, 63000, 1.31, 0.28, 330000, 490000, 600000, 2 },
	{ "played, heavy", 330, 235, 112000, 1.36, 0.28, 450000, 780000, 2000000, 2 },
};

struct Builder
{
	Mesh m;
	Random& random;
	explicit Builder(Random& r) : random(r) {}
	void corner(float x, float y, float z)
	{
		Vertex v = {};
		v.position[0] = x / 320 - 1; v.position[1] = 1 - y / 180; v.position[2] = z; v.position[3] = 1;
		v.normal[2] = 1;
		for(int k = 0; k < 4; ++k) v.color[k] = 0.5f;
		v.texcoord[0] = x / 128; v.texcoord[1] = y / 128;
		m.v.push_back(v);
	}
	// w and h in pixels. shared: two corners are the last ones of the quad before.
	void quad(float w, float h, float z, bool back, bool outside, bool shared)
	{
		if(!shared || m.v.empty())
		{
			x_ = random.range(0, 640 - w); y_ = random.range(0, 360 - h);
			if(outside) x_ += 1300;
			corner(x_, y_, z); corner(x_, y_ + h, z);
		}
		x_ += w;
		corner(x_, y_, z); corner(x_, y_ + h, z);
		const uint16_t n = static_cast<uint16_t>(m.v.size() - 4);
		const int order[2][6] = { { 0, 1, 3, 0, 3, 2 }, { 0, 3, 1, 0, 2, 3 } };
		for(int k : order[back]) m.i.push_back(static_cast<uint16_t>(n + k));
	}

private:
	float x_ = 0, y_ = 0;
};

bool render_load(Backend& backend, const Load& load, int width, int height, std::vector<uint32_t>& picture)
{
	Frame f(backend, width, height);
	if(!f.ready()) return false;
	Random random(11);
	const float background[4] = { 0, 0, 0, 1 };
	f.context.set_target(f.target);
	tables(f.context);
	f.context.clear(Rect{ 0, 0, 640, 360 }, background, true, 1.0f);
	Texture* textures[8];
	for(int i = 0; i < 8; ++i) textures[i] = f.texture(i < 6 ? 128 : 256, i % 3, i % 2 ? KVGPU_FORMAT_BC3 : KVGPU_FORMAT_BC1, static_cast<uint32_t>(i + 1));

	Draw d = f.base(identity());
	memcpy(d.clip, identity().m, sizeof(d.clip));
	d.cull = KVGPU_CULL_CW;
	d.mode = KVGPU_MODE_LIT;
	d.fog = true;
	d.ambient[0] = d.ambient[1] = d.ambient[2] = 0.3f;
	const float lamp[3] = { 0, 0, 1 };
	Frame::place_light(d, identity(), lamp, 3);
	d.light_color[0] = d.light_color[1] = d.light_color[2] = 0.5f;

	const double separate = std::max(0.0, load.vertices - 1); // quads that share no corner
	const int quads = load.triangles / 2, blended_quads = load.blended_draws * 6, solid_quads = quads - blended_quads;
	const double visible = solid_quads * load.drawn;
	const float shaded_area = static_cast<float>((load.solid_shaded - 230400) / (visible / 2)), hidden_area = static_cast<float>(load.solid_hidden / (visible / 2));
	{
		Builder b(random);
		b.quad(640, 360, 0.5f, false, false, false);
		d.texture[0] = textures[0];
		f.draw(d, b.m);
	}
	float near_depth = 0.49f;
	int done = 0;
	for(int i = 0; i < load.solid_draws; ++i)
	{
		Builder b(random);
		const int until = static_cast<int>(static_cast<long>(solid_quads) * (i + 1) / load.solid_draws);
		for(; done < until; ++done)
		{
			// The culled ones come in groups, as the far side of an object does.
			const bool seen = done % 100 < load.drawn * 100;
			const bool hidden = done & 1;
			const float side = std::sqrt(std::max(0.5f, hidden ? hidden_area : shaded_area));
			near_depth -= seen && !hidden ? 0.9f / solid_quads : 0;
			const bool shared = random.unit() > separate, outside = !seen && !shared;
			b.quad(side, side, hidden ? 0.8f : near_depth, !seen && !outside, outside, shared);
		}
		d.texture[0] = textures[i % 8];
		f.draw(d, b.m);
	}
	d.mode = KVGPU_MODE_COPY;
	d.light_on = d.fog = false;
	d.depth_write = false;
	const float side = std::sqrt(static_cast<float>(load.blended) / blended_quads);
	for(int i = 0; i < load.blended_draws; ++i)
	{
		Builder b(random);
		for(int q = 0; q < 6; ++q) b.quad(side, side, -0.9f, false, false, false);
		d.blend = i % 4 ? KVGPU_BLEND_ADD : KVGPU_BLEND_ALPHA;
		d.color[0] = d.color[1] = d.color[2] = d.color[3] = 0.1f;
		d.texture[0] = textures[i % 8];
		f.draw(d, b.m);
	}

	f.context.set_target(nullptr);
	tables(f.context);
	const float w = static_cast<float>(width), h = static_cast<float>(height), white[4] = { 1, 1, 1, 1 }, normal[3] = { 0, 0, 1 };
	const float corners[4][3] = { { 0, 0, 0 }, { w, 0, 0 }, { w, h, 0 }, { 0, h, 0 } };
	Mesh full;
	full.quad(corners, normal, white, 1, 1);
	for(int layer = 0; layer < load.layers; ++layer)
	{
		Draw p;
		memcpy(p.clip, screen(w, h).m, sizeof(p.clip));
		p.mode = KVGPU_MODE_COPY;
		p.viewport = p.scissor = Rect{ 0, 0, width, height };
		if(layer == 0)
		{
			p.texture[0] = f.target;
			p.sampler[0].clamp_u = p.sampler[0].clamp_v = true;
			p.gamma = p.covers_target = true;
		}
		else
		{
			p.blend = KVGPU_BLEND_ALPHA;
			p.color[0] = p.color[1] = p.color[2] = 0; p.color[3] = 0.25f;
		}
		f.draw(p, full);
	}
	if(!f.context.present() || !f.context.wait_idle()) return false;
	picture.resize(static_cast<size_t>(width) * height);
	memcpy(&picture[0], f.context.displayed_pixels(), picture.size() * 4);
	return true;
}

} // namespace
} // namespace kvgpu

int main(int argc, char** argv)
{
	long only = -1;
	bool fast = false; // only the model, to check the weights
	int layers = 0;    // these two replace the numbers of the table
	double vertices = 0;
	for(int i = 1; i < argc; ++i)
	{
		sscanf(argv[i], "+count=%ld", &only);
		sscanf(argv[i], "+layers=%d", &layers);
		sscanf(argv[i], "+vertices=%lf", &vertices);
		fast |= !strcmp(argv[i], "+model");
	}
	int failures = 0, index = 0;
	for(kvgpu::Load load : kvgpu::kLoads)
	{
		if(only >= 0 && only != index++) continue;
		if(layers) load.layers = layers;
		if(vertices > 0) load.vertices = vertices;
		std::vector<uint32_t> picture[2];
		uint32_t c[kvgpu::kCounters] = {};
		for(int i = 0; i < (fast ? 1 : 2); ++i)
		{
			std::unique_ptr<kvgpu::Backend> backend = kvgpu::create_backend(i ? "verilator" : "model", 256u << 20);
			if(!kvgpu::render_load(*backend, load, 1280, 720, picture[i]))
			{
				printf("%s failed: %s\n", load.name, backend->error().c_str());
				return 1;
			}
			for(uint32_t k = 0; k < kvgpu::kCounters; ++k) c[k] = backend->read_register(KVGPU_REG_PERF_CYCLES + 4 * k);
		}
		const bool same = fast || picture[0] == picture[1];
		printf("%-14s %s; busy %u clocks = %.1f ms at 200 MHz; vertices %u, triangles %u/%u, raster %u, fragments %u, shaded %u, "
			"waiting for textures %u, for geometry %u, words read %u, written %u\n", load.name, same ? "same picture" : "DIFFERENT PICTURE",
			c[1], c[1] / 200e3, c[2], c[3], c[4], c[5], c[6], c[7], c[11], c[12], c[13], c[14]);
		fflush(stdout);
		failures += !same;
	}
	return failures != 0;
}
