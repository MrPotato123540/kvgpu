// SPDX-License-Identifier: Apache-2.0
// kv_raster against the model's rasterize(), then a mesh without gaps: every
// pixel of a jittered grid must come out exactly once.
#include <algorithm>
#include <deque>

#include "Vtb_raster.h"
#include "pack.h"
#include "triangles.h"

struct Expected { int x, y, slot; bool last; uint32_t z; uint64_t e[3]; };

static Vtb_raster top;
static std::deque<Expected> expected;
static long pixels = 0, clocks = 0;
static int stall = 0; // percent
static std::vector<int> hits;

static void tick()
{
	top.out_ready = !tb::chance(stall);
	top.clk = 0; top.eval();
	if(top.out_valid && top.out_ready)
	{
		const uint64_t out = static_cast<uint64_t>(top.out);
		const int x = static_cast<int>((out >> 33) & 1023), y = static_cast<int>((out >> 24) & 511);
		if(expected.empty()) tb::check(false, "pixel nobody asked for", pixels);
		else
		{
			const Expected e = expected.front();
			expected.pop_front();
			bool same = static_cast<int>((out >> 43) & 15) == e.slot && ((out >> 47) & 1) == (e.last ? 1u : 0u);
			if(!e.last)
			{
				same = same && x == e.x && y == e.y && (out & 0xffffff) == e.z;
				for(int i = 0; i < 3; ++i) same = same && tb::take(&top.out_e[0], 43 * i, 43) == e.e[i];
				if(!hits.empty()) ++hits[static_cast<size_t>(y * 640 + x)];
			}
			tb::check(same, "pixel", pixels);
		}
		++pixels;
	}
	top.clk = 1; top.eval();
	++clocks;
}

static void draw(const kv::Triangle& t, int slot)
{
	std::vector<kv::Pixel> list;
	kv::rasterize(t, list);
	for(const kv::Pixel& p : list)
	{
		Expected e = { p.x, p.y, slot, false, p.z, {} };
		for(int i = 0; i < 3; ++i) e.e[i] = static_cast<uint64_t>(t.e[i] + t.ex[i] * p.x + t.ey[i] * p.y);
		expected.push_back(e);
	}
	expected.push_back(Expected{ 0, 0, slot, true, 0, {} });
	tb::Packer p(&top.edges[0], (tb::kEdgeBits + 31) / 32);
	tb::put_edges(p, t);
	top.tri_slot = static_cast<uint8_t>(slot);
	top.tri_valid = 1;
	top.clk = 0; top.eval();
	while(!top.tri_ready) { tick(); top.clk = 0; top.eval(); }
	tick();
	top.tri_valid = 0;
}

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 100000), mesh = tb::count(argc, argv, 100000);
	kv::State state = {};
	top.rst = 1; tick(); tick(); top.rst = 0;
	long drawn = 0;
	for(long i = 0; drawn < count; ++i)
	{
		if(i % 64 == 0) { state = kv::State(); tb::random_target(state, tb::chance(80) ? 64 : 640, tb::chance(80) ? 64 : 360); stall = tb::chance(50) ? 0 : tb::range(0, 90); }
		kv::Triangle t;
		if(tb::random_triangle(state, t)) draw(t, static_cast<int>(drawn++ & 15));
	}
	while(!expected.empty() && clocks < 4000000000L) tick();
	const long random_pixels = pixels;

	// Grid of 16 x 8 cells over a tile of 64 x 32, corners moved at random.
	state = kv::State();
	state.w[KVGPU_ST_TILE_SIZE] = 64 | (32 << 16);
	state.w[KVGPU_ST_SCISSOR_MAX] = 0x0fff0fff;
	stall = 0;
	long triangles = 0;
	while(triangles < mesh)
	{
		int px[9][17], py[9][17];
		for(int y = 0; y < 9; ++y)
			for(int x = 0; x < 17; ++x)
			{
				px[y][x] = x * 1024 + (x % 16 ? tb::range(-250, 250) : (x ? 300 : -300));
				py[y][x] = y * 1024 + (y % 8 ? tb::range(-250, 250) : (y ? 300 : -300));
				if(tb::chance(20)) { px[y][x] = (px[y][x] & ~255) | 128; py[y][x] = (py[y][x] & ~255) | 128; } // on pixel centers
			}
		for(int x = 0; x < 17; ++x) { py[0][x] = -300; py[8][x] = 8 * 1024 + 300; }
		for(int y = 0; y < 9; ++y) { px[y][0] = -300; px[y][16] = 16 * 1024 + 300; }
		hits.assign(640 * 360, 0);
		for(int y = 0; y < 8; ++y)
			for(int x = 0; x < 16; ++x)
			{
				kv::ScreenVertex c[4] = {};
				for(int k = 0; k < 4; ++k)
				{
					c[k].x = px[y + (k >> 1)][x + (k & 1)];
					c[k].y = py[y + (k >> 1)][x + (k & 1)];
					c[k].iw = kv::kFpOne;
				}
				auto turns = [&c](int i, int j, int k) {
					return static_cast<int64_t>(c[j].x - c[i].x) * (c[k].y - c[i].y) - static_cast<int64_t>(c[k].x - c[i].x) * (c[j].y - c[i].y) > 0;
				};
				static const int split[2][2][3] = { { { 0, 1, 3 }, { 0, 3, 2 } }, { { 0, 1, 2 }, { 1, 3, 2 } } };
				const bool first = turns(0, 1, 3) && turns(0, 3, 2), second = turns(0, 1, 2) && turns(1, 3, 2); // a cell may be concave
				const int(*s)[3] = split[first && second ? tb::range(0, 1) : first ? 0 : 1];
				for(int h = 0; h < 2; ++h)
				{
					kv::Triangle t;
					++triangles;
					if(kv::setup_triangle(state, c[s[h][0]], c[s[h][1]], c[s[h][2]], t)) draw(t, static_cast<int>(triangles & 15));
				}
			}
		while(!expected.empty()) tick();
		for(int y = 0; y < 32; ++y) for(int x = 0; x < 64; ++x) tb::check(hits[static_cast<size_t>(y * 640 + x)] == 1, "mesh pixel not drawn exactly once", triangles);
	}
	printf("raster: %ld random triangles, %ld pixels; mesh of %ld triangles; %ld clocks\n", drawn, random_pixels, triangles, clocks);
	return tb::finish("raster", drawn + triangles);
}
