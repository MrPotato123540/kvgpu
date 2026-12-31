// SPDX-License-Identifier: Apache-2.0
// kv_cull and kv_setup against the model's setup_triangle().
#include <algorithm>
#include <deque>

#include "Vtb_setup.h"
#include "slots.h"
#include "triangles.h"

struct Expected { kv::Triangle t; long at; };

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 200000);
	Vtb_setup top;
	std::deque<Expected> expected;
	tb::Slots slots;
	long at = 0, clocks = 0, given = 0, sent = 0;
	int release = 0, stall = 0;
	auto tick = [&]() {
		top.out_ready = !tb::chance(stall);
		top.free = release > 0 && !tb::chance(stall);
		top.clk = 0; top.eval();
		if(top.free) --release;
		given += top.give_back;
		slots.take_values(&top.values[0]);
		if(top.out_valid && top.out_ready)
		{
			if(expected.empty()) tb::check(false, "triangle nobody asked for", at);
			else
			{
				slots.compare(expected.front().t, &top.out[0], top.out_slot, at);
				expected.pop_front();
			}
			++at; ++release;
		}
		top.clk = 1; top.eval();
		++clocks;
	};
	top.rst = 1; tick(); tick(); top.rst = 0;
	while(at < count)
	{
		kv::State state = {};
		tb::random_target(state);
		state.w[KVGPU_ST_RASTER] = static_cast<uint32_t>(tb::range(0, 2)) << KVGPU_RASTER_CULL_SHIFT | (tb::chance(30) ? 1u << KVGPU_RASTER_OFFSET_SHIFT : 0);
		state.w[KVGPU_ST_SHADE] = static_cast<uint32_t>(tb::bits(2));
		state.w[KVGPU_ST_OFFSET_UNITS] = tb::real(-0.01f, 0.01f);
		state.w[KVGPU_ST_OFFSET_SLOPE] = tb::real(-3, 3);
		state.w[KVGPU_ST_TEX0_SIZE] = static_cast<uint32_t>(tb::bits(tb::range(1, 12)) | (tb::bits(tb::range(1, 12)) << 12));
		tb::Packer st(&top.st[0], 128);
		for(uint32_t w : state.w) st.put(w, 32);
		const bool offset = KV_FIELD(state.w[KVGPU_ST_RASTER], KVGPU_RASTER_OFFSET) != 0;
		for(int i : { KVGPU_ST_OFFSET_UNITS, KVGPU_ST_OFFSET_SLOPE })
		{
			top.const_we = 1; top.const_addr = static_cast<uint8_t>(i); top.const_data = offset ? state.w[i] : 0;
			tick();
		}
		top.const_we = 0;
		stall = tb::chance(50) ? 0 : tb::range(0, 80);
		// 32 vertices, then triangles between them.
		kv::ScreenVertex v[32];
		const kv::Rect tile = state.tile();
		const int spread = tb::range(0, 12), reach = 1 << tb::range(2, 11), wide = tb::chance(20) ? tb::range(1, 120) : 3;
		for(int n = 0; n < 32; ++n)
		{
			kv::ScreenVertex& p = v[n];
			p.x = std::max(-524288, std::min(524287, (tb::range(tile.x0, tile.x1) + tb::range(-reach, reach)) * 256 + tb::range(0, 255)));
			p.y = std::max(-524288, std::min(524287, (tb::range(tile.y0, tile.y1) + tb::range(-reach, reach)) * 256 + tb::range(0, 255)));
			p.z = tb::real(-1, 2);
			p.iw = tb::chance(2) ? 0 : kv::fp_scale2(tb::real(1, 2), tb::range(-spread, 0) - 3);
			for(int i = 0; i < kv::kAttributes; ++i) p.a[i] = tb::chance(10) ? 0 : kv::fp_scale2(tb::real(-1, 1), tb::range(-wide, wide));
			for(int i = 0; i < 15; ++i)
			{
				top.vertex_we = 1; top.vertex_addr = static_cast<uint16_t>(16 * n + i);
				top.vertex_data = i < 13 ? p.a[i] : i == 13 ? p.z : p.iw;
				tick();
			}
		}
		top.vertex_we = 0;
		for(int n = 0; n < 100; ++n)
		{
			int c[3];
			for(int& i : c) i = tb::range(0, 31);
			Expected e;
			e.at = sent;
			top.in_drop = tb::chance(5);
			if(!top.in_drop && kv::setup_triangle(state, v[c[0]], v[c[1]], v[c[2]], e.t)) expected.push_back(e);
			top.in_corner = static_cast<uint32_t>(c[0] | (c[1] << 6) | (c[2] << 12));
			tb::Packer x(reinterpret_cast<uint32_t*>(&top.in_x), 2), y(reinterpret_cast<uint32_t*>(&top.in_y), 2);
			for(int i : c) { x.put(static_cast<uint64_t>(v[i].x), 20); y.put(static_cast<uint64_t>(v[i].y), 20); }
			top.in_valid = 1; top.clk = 0; top.eval();
			while(!top.in_ready) { tick(); top.clk = 0; top.eval(); }
			tick(); top.in_valid = 0; ++sent;
		}
		for(int wait = 0; !expected.empty() || given < sent || release; ) { tick(); if(++wait > 100000) { fprintf(stderr, "stuck: %zu triangles, %ld of %ld given back\n", expected.size(), given, sent); return 1; } }
	}
	printf("setup: %ld triangles in, %ld out, %ld clocks\n", sent, at, clocks);
	return tb::finish("setup", at);
}
