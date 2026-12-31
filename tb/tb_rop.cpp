// SPDX-License-Identifier: Apache-2.0
// kv_ztest, kv_rop and kv_fbmem: many small triangles over each other in a
// small tile, then the whole tile memory against the model's functions.
#include <algorithm>

#include "Vtb_rop.h"
#include "pack.h"
#include "triangles.h"

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 100000);
	Vtb_rop top;
	int used = 0, stall = 0;
	auto tick = [&]() {
		top.stall = tb::chance(stall);
		top.clk = 0; top.eval();
		if(top.free) --used;
		top.clk = 1; top.eval();
	};
	top.rst = 1; tick(); tick(); top.rst = 0;
	long triangles = 0, pixels = 0;
	std::vector<uint32_t> color(640 * 360), depth(640 * 360);
	for(uint32_t& c : color) c = 0;
	bool first = true;
	while(triangles < count)
	{
		kv::State state = {};
		tb::random_target(state, 40, 24);
		const kv::Rect tile = state.tile();
		uint32_t& raster = state.w[KVGPU_ST_RASTER];
		tb::set_field(raster, KVGPU_RASTER_DEPTH_TEST_SHIFT, tb::chance(80));
		tb::set_field(raster, KVGPU_RASTER_DEPTH_WRITE_SHIFT, tb::chance(70));
		tb::set_field(raster, KVGPU_RASTER_COMPARE_SHIFT, static_cast<uint32_t>(tb::bits(3)));
		tb::set_field(raster, KVGPU_RASTER_BLEND_SHIFT, static_cast<uint32_t>(tb::range(0, 5)));
		tb::set_field(raster, KVGPU_RASTER_COLOR_MASK_SHIFT, tb::chance(70) ? 15 : static_cast<uint32_t>(tb::bits(4)));
		state.w[KVGPU_ST_COVERAGE] = static_cast<uint32_t>(tb::bits(24));
		const bool late = tb::chance(40), dither = tb::chance(20), test = KV_FIELD(raster, KVGPU_RASTER_DEPTH_TEST) != 0;
		stall = tb::chance(50) ? 0 : tb::range(0, 80);
		top.raster = raster; top.late = late; top.dither = dither; top.coverage = state.w[KVGPU_ST_COVERAGE];
		top.tile_x = static_cast<uint16_t>(tile.x0); top.tile_y = static_cast<uint16_t>(tile.y0);
		if(first)
		{
			// Fill the memory.
			top.outside = 1; top.we = 1;
			for(uint32_t a = 0; a < 57600; ++a)
			{
				tb::Packer c(&top.color_in[0], 4), d(&top.depth_in[0], 3);
				for(uint32_t i = 0; i < 4; ++i)
				{
					color[4 * a + i] = static_cast<uint32_t>(tb::bits(32));
					depth[4 * a + i] = static_cast<uint32_t>(tb::bits(24));
					c.put(color[4 * a + i], 32); d.put(depth[4 * a + i], 24);
				}
				top.addr = static_cast<uint16_t>(a);
				tick();
			}
			top.outside = 0; top.we = 0; first = false;
		}
		for(int n = 0; n < 60; ++n)
		{
			kv::Triangle t;
			if(!tb::random_triangle(state, t)) continue;
			const uint32_t seed = static_cast<uint32_t>(tb::bits(8));
			std::vector<kv::Pixel> list;
			kv::rasterize(t, list);
			for(const kv::Pixel& p : list)
			{
				++pixels;
				uint32_t &c = color[static_cast<size_t>(p.y * 640 + p.x)], &d = depth[static_cast<size_t>(p.y * 640 + p.x)];
				if(test && !kv::depth_passes(KV_FIELD(raster, KVGPU_RASTER_COMPARE), p.z, d)) continue;
				if(dither && kv::dither_kills(state, tile.x0 + p.x, tile.y0 + p.y)) continue;
				const uint32_t h = ((static_cast<uint32_t>(p.x) << 7) | (p.y & 127)) * 2654435761u + seed * 40503u;
				if(late && (h & 31) < 8) continue;
				const uint32_t b = kv::blend(KV_FIELD(raster, KVGPU_RASTER_BLEND), h ^ (h >> 13), c);
				uint32_t mask = 0;
				for(int i = 0; i < 4; ++i) if((raster >> (KVGPU_RASTER_COLOR_MASK_SHIFT + i)) & 1) mask |= 255u << (8 * i);
				c = (c & ~mask) | (b & mask);
				if(test && KV_FIELD(raster, KVGPU_RASTER_DEPTH_WRITE)) d = p.z;
			}
			while(used >= 16) tick();
			tb::Packer e(&top.edges[0], (tb::kEdgeBits + 31) / 32);
			tb::put_edges(e, t);
			top.tri_slot = static_cast<uint8_t>(triangles & 15); top.tri_seed = static_cast<uint8_t>(seed);
			top.tri_valid = 1; top.clk = 0; top.eval();
			while(!top.tri_ready) { tick(); top.clk = 0; top.eval(); }
			tick(); top.tri_valid = 0;
			++used; ++triangles;
		}
		while(used) tick();
		// Compare the tile.
		tick(); tick();
		top.outside = 1;
		for(uint32_t y = 0; y < 24; ++y)
			for(uint32_t x = 0; x < 40; x += 4)
			{
				top.addr = static_cast<uint16_t>((y * 640 + x) / 4);
				for(int i = 0; i < 6; ++i) tick();
				for(uint32_t i = 0; i < 4; ++i)
				{
					tb::check(tb::take(&top.color_out[0], static_cast<int>(32 * i), 32) == color[y * 640 + x + i], "color", triangles);
					tb::check(tb::take(&top.depth_out[0], static_cast<int>(24 * i), 24) == depth[y * 640 + x + i], "depth", triangles);
				}
			}
		top.outside = 0;
	}
	printf("rop: %ld triangles, %ld pixels\n", triangles, pixels);
	return tb::finish("rop", pixels);
}
