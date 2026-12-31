// SPDX-License-Identifier: Apache-2.0
// The whole pixel pipeline on the test scenes: the model does the geometry,
// the triangles go into the RTL, and after every draw the tile memory must
// equal the model's in every bit.
#include <algorithm>
#include <deque>

#include "../libkvgpu/tests/scenes.h"
#include "Vtb_pixel.h"
#include "pack.h"
#include "tb.h"

class Bench : public kv::DrawObserver
{
public:
	Bench() : color(640 * 360), depth(640 * 360) { top.rst = 1; tick(); tick(); top.rst = 0; }
	void begin(kv::Gpu& gpu, kv::Memory& m) override
	{
		memory = &m;
		color = gpu.color; depth = gpu.depth;
		const kv::State& s = gpu.state;
		tb::Packer st(&top.st[0], 128);
		for(uint32_t w : s.w) st.put(w, 32);
		for(int t = 0; t < 4; ++t)
			for(int i = 0; i < (t == KVGPU_LUT_GAMMA ? 256 : 1024); ++i)
				if(fresh || lut[t][i] != s.lut[t][i])
				{
					lut[t][i] = s.lut[t][i];
					top.lut_we = 1; top.lut_table = static_cast<uint8_t>(t); top.lut_addr = static_cast<uint16_t>(i); top.lut_data = lut[t][i];
					tick();
				}
		top.lut_we = 0; fresh = false;
		top.flush = 1; tick(); top.flush = 0; tick();
		while(top.flushing) tick();
	}
	void triangle(const kv::Triangle& t) override
	{
		while(used >= 16) tick();
		tb::send_values(top, [this]() { tick(); }, t, slot);
		tb::Packer e(&top.edges[0], (tb::kEdgeBits + 31) / 32);
		tb::put_edges(e, t);
		top.tri_slot = static_cast<uint8_t>(slot);
		slot = (slot + 1) & 15; ++used;
		top.tri_valid = 1; top.clk = 0; top.eval();
		while(!top.tri_ready) { tick(); top.clk = 0; top.eval(); }
		tick(); top.tri_valid = 0;
		++triangles;
	}
	void end(kv::Gpu& gpu) override
	{
		long waited = 0;
		do { tick(); if(++waited > 20000000) { fprintf(stderr, "the pipeline does not come to rest\n"); exit(1); } } while(used);
		tick(); tick();
		++draws;
		for(size_t i = 0; i < color.size(); ++i)
		{
			if(color[i] != gpu.color[i]) { tb::check(false, "color", draws); ++wrong; }
			if(depth[i] != gpu.depth[i]) { tb::check(false, "depth", draws); ++wrong; }
		}
	}

	Vtb_pixel top;
	std::vector<uint32_t> color, depth;
	kv::Memory* memory = nullptr;
	uint32_t lut[4][1024];
	long draws = 0, triangles = 0, wrong = 0, now = 0, fragments = 0, shaded = 0, texels = 0, misses = 0, stalls = 0, walking = 0;
	int stall = 0, slot = 0, used = 0;
	bool fresh = true;

private:
	struct Read { bool re; uint32_t addr; };
	struct Word { long due; uint64_t addr; };
	void tick()
	{
		// Texture memory.
		top.req_ready = !tb::chance(stall);
		top.rsp_valid = 0;
		if(!bus.empty() && bus.front().due <= now)
		{
			memset(&top.rsp_data[0], 0, 16);
			memory->read(bus.front().addr << 4, &top.rsp_data[0], 16);
			top.rsp_valid = 1;
			bus.pop_front();
		}
		// Tile memory: reads were given 5 clocks ago and see the writes of
		// earlier clocks.
		top.clk = 0; top.eval();
		if(top.req_valid && top.req_ready)
			for(uint64_t i = 0; i <= top.req_len; ++i) bus.push_back(Word{ now + 60, top.req_addr + i });
		uint32_t c[4] = {}, d[4] = {};
		if(top.color_re) memcpy(c, &color[top.color_raddr * 4u], 16);
		if(top.depth_re) memcpy(d, &depth[top.depth_raddr * 4u], 16);
		for(uint32_t i = 0; i < 16; ++i)
			if((top.color_we >> i) & 1)
				reinterpret_cast<uint8_t*>(&color[top.color_waddr * 4u])[i] = reinterpret_cast<uint8_t*>(&top.color_wdata[0])[i];
		for(int i = 0; i < 4; ++i)
			if((top.depth_we >> i) & 1) depth[top.depth_waddr * 4u + static_cast<uint32_t>(i)] = static_cast<uint32_t>(tb::take(&top.depth_wdata[0], 24 * i, 24));
		used -= top.free;
		fragments += top.count_fragment; shaded += top.count_shaded; texels += top.count_texel; misses += top.count_miss;
		stalls += top.count_stall_tex; walking += top.count_raster;
		top.clk = 1; top.eval();
		// line[4] was read 5 clocks before the coming one.
		memmove(cl + 1, cl, sizeof(cl) - sizeof(cl[0])); memmove(dl + 1, dl, sizeof(dl) - sizeof(dl[0]));
		memcpy(cl[0], c, 16); memcpy(dl[0], d, 16);
		memcpy(&top.color_rdata[0], cl[4], 16);
		tb::Packer p(&top.depth_rdata[0], 3);
		for(uint32_t v : dl[4]) p.put(v, 24);
		++now;
	}
	uint32_t cl[5][4] = {}, dl[5][4] = {};
	std::deque<Word> bus;
};

int main(int argc, char** argv)
{
	const long only = tb::count(argc, argv, -1);
	Bench bench;
	for(int scene = 0; scene < kvgpu::kSceneCount; ++scene)
	{
		if(only >= 0 && only != scene) continue;
		const Bench* b = &bench;
		const long draws = b->draws, triangles = b->triangles, wrong = b->wrong, now = b->now, fragments = b->fragments, shaded = b->shaded, texels = b->texels, misses = b->misses;
		bench.stall = scene % 2 ? 30 : 0;
		std::unique_ptr<kvgpu::Backend> backend = kvgpu::create_backend("model", 64u << 20);
		kv::draw_observer = &bench;
		std::vector<uint32_t> picture;
		if(!kvgpu::render_scene(*backend, scene, 1280, 720, picture)) { fprintf(stderr, "%s\n", backend->error().c_str()); return 1; }
		kv::draw_observer = nullptr;
		printf("%-10s %ld draws, %ld triangles, %ld fragments, %ld shaded, %ld texels, %ld blocks missed, %ld clocks, %ld different values\n", kvgpu::kScenes[scene].name,
			b->draws - draws, b->triangles - triangles, b->fragments - fragments, b->shaded - shaded, b->texels - texels, b->misses - misses, b->now - now, b->wrong - wrong);
		fflush(stdout);
	}
	return tb::finish("pixel", bench.fragments);
}
