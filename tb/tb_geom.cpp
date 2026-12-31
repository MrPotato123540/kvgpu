// SPDX-License-Identifier: Apache-2.0
// The geometry unit against the model: random meshes that cross all clip
// planes, with random waiting of the memory and of the pixel pipeline.
#include <algorithm>
#include <deque>
#include <unordered_map>

#include "Vtb_geom.h"
#include "slots.h"
#include "triangles.h"

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 100000);
	Vtb_geom top;
	tb::Slots slots;
	struct Word { long due; uint64_t addr; int client; };
	std::deque<kv::Triangle> expected;
	std::deque<Word> bus;
	std::vector<uint8_t> memory(8 << 20);
	const uint64_t base = 0x800000000ull;
	long at = 0, now = 0, vertices = 0, clipped = 0, triangles = 0, last_due = 0, setups = 0;
	int release = 0, stall = 0, delay = 30;
	bool error = false;
	auto tick = [&]() {
		top.tri_ready = !tb::chance(stall);
		top.free = release > 0 && !tb::chance(stall);
		top.index_req_ready = !tb::chance(stall);
		top.vertex_req_ready = !tb::chance(stall);
		top.index_rsp_valid = top.vertex_rsp_valid = 0;
		if(!bus.empty() && bus.front().due <= now)
		{
			(bus.front().client ? top.vertex_rsp_valid : top.index_rsp_valid) = 1;
			memcpy(&top.rsp_data[0], &memory[((bus.front().addr << 4) - base) % memory.size()], 16);
			bus.pop_front();
		}
		top.clk = 0; top.eval();
		if(top.free) --release;
		vertices += top.count_vertex; setups += top.count_setup; triangles += top.count_triangle;
		error = error || top.index_error;
		for(int c = 0; c < 2; ++c)
			if(c ? top.vertex_req_valid && top.vertex_req_ready : top.index_req_valid && top.index_req_ready)
			{
				last_due = std::max(last_due, now + delay + tb::range(0, 10));
				for(uint64_t i = 0; i <= (c ? top.vertex_req_len : top.index_req_len); ++i)
					bus.push_back(Word{ last_due, (c ? top.vertex_req_addr : top.index_req_addr) + i, c });
			}
		slots.take_values(&top.values[0]);
		if(top.tri_valid && top.tri_ready)
		{
			if(expected.empty()) tb::check(false, "triangle nobody asked for", at);
			else { slots.compare(expected.front(), &top.edges[0], top.tri_slot, at); expected.pop_front(); }
			++at; ++release;
		}
		top.clk = 1; top.eval();
		++now;
	};
	top.rst = 1; tick(); tick(); top.rst = 0;
	for(long draws = 0; triangles < count; ++draws)
	{
		kv::State s = {};
		tb::random_target(s);
		s.w[KVGPU_ST_RASTER] = static_cast<uint32_t>(tb::range(0, 2)) << KVGPU_RASTER_CULL_SHIFT | (tb::chance(30) ? 1u << KVGPU_RASTER_OFFSET_SHIFT : 0);
		s.w[KVGPU_ST_SHADE] = static_cast<uint32_t>(tb::bits(2));
		s.w[KVGPU_ST_OFFSET_UNITS] = tb::real(-0.01f, 0.01f);
		s.w[KVGPU_ST_OFFSET_SLOPE] = tb::real(-3, 3);
		s.w[KVGPU_ST_TEX0_SIZE] = static_cast<uint32_t>(tb::bits(tb::range(1, 12)) | (tb::bits(tb::range(1, 12)) << 12));
		const kv::Rect tile = s.tile();
		const float w = static_cast<float>(tile.x1 + tb::range(0, 300)), h = static_cast<float>(tile.y1 + tb::range(0, 300));
		const float view[4] = { w / 2, w / 2, -h / 2, h / 2 };
		for(int i = 0; i < 4; ++i) s.w[KVGPU_ST_VIEWPORT + i] = kv::fp(view[i]);
		for(int i = KVGPU_ST_MATRIX_CLIP; i < KVGPU_ST_MATRIX_UV + 8; ++i) s.w[i] = tb::chance(10) ? 0 : tb::real(-1.5f, 1.5f);
		const bool wild = tb::chance(5); // any bit pattern
		if(wild) for(int i = KVGPU_ST_MATRIX_CLIP; i < KVGPU_ST_MATRIX_UV + 8; ++i) if(tb::chance(30)) s.w[i] = static_cast<uint32_t>(tb::bits(32));
		if(tb::chance(80)) // a camera: w = -z + something
		{
			const float m[16] = { 1.1f, 0, 0, 0, 0, 1.7f, 0, 0, 0, 0, -1.01f, -0.1f, 0, 0, -1, tb::chance(20) ? 0.0f : tb::real_(1, 20) };
			for(int i = 0; i < 16; ++i) s.w[KVGPU_ST_MATRIX_CLIP + i] = kv::fp(m[i]);
		}
		const uint32_t vertex_count = static_cast<uint32_t>(tb::range(3, tb::chance(50) ? 40 : 400));
		s.w[KVGPU_ST_VERTEX_COUNT] = vertex_count;
		s.w[KVGPU_ST_VERTEX_BASE] = static_cast<uint32_t>(base >> 6) + static_cast<uint32_t>(tb::range(0, 60000));
		s.w[KVGPU_ST_INDEX_BASE] = static_cast<uint32_t>(base >> 6) + 65536 + static_cast<uint32_t>(tb::range(0, 60000));
		auto put = [&](uint64_t addr, const void* data, size_t bytes) { memcpy(&memory[addr - base], data, bytes); };
		const float size = static_cast<float>(1 << tb::range(0, 6)) / 4;
		for(uint32_t i = 0; i < vertex_count; ++i)
		{
			uint32_t v[18];
			for(int k = 0; k < 18; ++k) v[k] = wild && tb::chance(5) ? static_cast<uint32_t>(tb::bits(32)) : tb::real(-size, size);
			if(!tb::chance(5)) v[3] = kv::kFpOne;
			put(s.address(KVGPU_ST_VERTEX_BASE) + i * 72u, v, 72);
		}
		const int calls = tb::range(1, 3);
		tb::Packer st(&top.st[0], 128);
		for(uint32_t x : s.w) st.put(x, 32);
		for(int i = 0; i < 128; ++i)
		{
			top.state_we = 1; top.state_addr = static_cast<uint8_t>(i); top.state_data = s.w[i];
			tick();
		}
		top.state_we = 0;
		stall = tb::chance(50) ? 0 : tb::range(0, 70);
		delay = tb::range(1, 80);
		// Draws one after the other share the vertex cache.
		uint32_t total = 0;
		std::vector<uint16_t> indices;
		uint32_t counts[3];
		for(int c = 0; c < calls; ++c)
		{
			counts[c] = 3 * static_cast<uint32_t>(tb::range(0, 60));
			for(uint32_t i = 0; i < counts[c]; ++i)
			{
				const int near = static_cast<int>(total / 3) % static_cast<int>(vertex_count);
				indices.push_back(static_cast<uint16_t>(std::min<int>(static_cast<int>(vertex_count) - 1, tb::chance(80) ? near + tb::range(0, 5) : tb::range(0, static_cast<int>(vertex_count) - 1))));
				++total;
			}
			while(total % 32) { indices.push_back(0); ++total; }
		}
		if(!indices.empty()) put(s.address(KVGPU_ST_INDEX_BASE), &indices[0], indices.size() * 2);
		(void)calls;
		std::unordered_map<uint16_t, kv::Vertex> cache;
		// All draws of one state read from the same place, the first counts[c] indices.
		for(int c = 0; c < calls; ++c)
			for(uint32_t i = 0; i < counts[c]; i += 3)
			{
				const kv::Vertex* v[3];
				for(uint32_t k = 0; k < 3; ++k)
				{
					const uint16_t index = indices[i + k];
					auto f = cache.find(index);
					if(f == cache.end())
					{
						kv::f32 in[18];
						memcpy(in, &memory[s.address(KVGPU_ST_VERTEX_BASE) - base + index * 72u], 72);
						f = cache.emplace(index, kv::transform_vertex(s, in)).first;
					}
					v[k] = &f->second;
				}
				const std::vector<kv::Vertex> polygon = kv::clip_triangle(*v[0], *v[1], *v[2]);
				clipped += polygon.size() > 3;
				for(size_t k = 2; k < polygon.size(); ++k)
				{
					kv::Triangle t;
					if(kv::setup_triangle(s, kv::project(s, polygon[0]), kv::project(s, polygon[k - 1]), kv::project(s, polygon[k]), t)) expected.push_back(t);
				}
			}
		long wait = 0;
		for(int c = 0; c < calls; ++c)
		{
			top.start_count = counts[c];
			top.start = 1; top.clk = 0; top.eval();
			while(!top.start_ready) { tick(); if(++wait > 2000000) { fprintf(stderr, "stuck in draw %ld\n", draws); return 1; } top.clk = 0; top.eval(); }
			tick(); top.start = 0;
		}
		top.clk = 0; top.eval();
		while(!top.idle || release) { tick(); if(++wait > 2000000) { fprintf(stderr, "stuck in draw %ld, %zu triangles missing\n", draws, expected.size()); return 1; } top.clk = 0; top.eval(); }
		tb::check(expected.empty(), "triangle missing", draws);
		expected.clear();
	}
	tb::check(!error, "index error", 0);
	printf("geom: %ld vertices, %ld triangles in, %ld clipped with more corners, %ld drawn, %ld clocks\n", vertices, triangles, clipped, at, now);
	return tb::finish("geom", triangles);
}
