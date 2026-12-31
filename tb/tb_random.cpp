// SPDX-License-Identifier: Apache-2.0
// Random command lists on the RTL and on the model: the same memory, fences,
// error codes and counters afterwards. A part of the lists is damaged on
// purpose; those must end with the model's error and not with a hang.
#include <algorithm>
#include <cstring>
#include <map>

#include "rtl_gpu.h"
#include "tb.h"

using namespace tb;

static const uint64_t kBase = 0x800000000ull;
static const uint32_t kRing = 4096, kUnit = static_cast<uint32_t>(kBase >> 6);
// Places in units of 64 bytes.
static const uint32_t kRingAt = 0, kListAt = 256, kVertexAt = 1024, kIndexAt = 3072, kTextureAt = 4096, kColorAt = 36864, kDepthAt = 53248, kEnd = 65536;

typedef std::vector<uint32_t> Words;

static float unit(float lo, float hi) { return lo + (hi - lo) * static_cast<float>(bits(24)) / 16777216.0f; }
static uint32_t f(float v) { uint32_t r; memcpy(&r, &v, 4); return r; }

struct Maker
{
	Words out;
	void set(uint32_t start, const Words& w)
	{
		out.push_back(KVGPU_PKT_SET | (start << KVGPU_PKT_SET_START_SHIFT) | static_cast<uint32_t>(w.size()));
		out.insert(out.end(), w.begin(), w.end());
	}
	void curve(uint32_t table, uint32_t bank)
	{
		out.push_back(KVGPU_PKT_LUT | (table << KVGPU_PKT_LUT_TABLE_SHIFT) | ((bank * 256) << KVGPU_PKT_LUT_START_SHIFT) | 256);
		int from = range(0, 65535);
		const int step = 1 << range(4, 13);
		for(int i = 0; i < 256; ++i)
		{
			const int to = std::max(0, std::min(65535, from + range(-step, step)));
			out.push_back(static_cast<uint32_t>(from) | (static_cast<uint32_t>(to - from) << 16));
			from = to;
		}
	}
	uint32_t width = 0, height = 0;
	void target()
	{
		width = 8u * static_cast<uint32_t>(range(1, chance(90) ? 16 : 80)); height = 4u * static_cast<uint32_t>(range(1, chance(90) ? 16 : 90));
		const uint32_t x = 8u * static_cast<uint32_t>(range(0, 40)), y = static_cast<uint32_t>(range(0, 300));
		set(KVGPU_ST_TILE_POS, { x | (y << 16), width | (height << 16), 0, 0x0fff0fff });
		out.push_back(KVGPU_PKT_CLEAR | 3);
		const float w = static_cast<float>(x + width) + unit(0, 100), h = static_cast<float>(y + height) + unit(0, 100);
		set(KVGPU_ST_VIEWPORT, { f(w / 2), f(w / 2), f(-h / 2), f(h / 2), f(unit(-0.01f, 0.01f)), f(unit(-3, 3)), static_cast<uint32_t>(bits(32)), static_cast<uint32_t>(bits(24)) });
		if(chance(30)) set(KVGPU_ST_SCISSOR_MIN, { static_cast<uint32_t>(range(0, static_cast<int>(x + width))) | (static_cast<uint32_t>(range(0, static_cast<int>(y + height))) << 16),
			static_cast<uint32_t>(range(static_cast<int>(x), 4095)) | (static_cast<uint32_t>(range(static_cast<int>(y), 4095)) << 16) });
		set(KVGPU_ST_COLOR_BASE, { kUnit + kColorAt + static_cast<uint32_t>(range(0, 1000)), 64u * static_cast<uint32_t>(range(static_cast<int>((width + 3) / 4), 200)),
			kUnit + kDepthAt + static_cast<uint32_t>(range(0, 1000)), 64u * static_cast<uint32_t>(range(static_cast<int>((width + 3) / 4), 180)) });
	}
	void geometry()
	{
		Words m;
		if(chance(80))
		{
			const float c[16] = { 1.1f, 0, 0, 0, 0, 1.7f, 0, 0, 0, 0, -1.01f, -0.1f, 0, 0, -1, unit(0, 10) };
			for(float v : c) m.push_back(f(v));
		}
		else for(int i = 0; i < 16; ++i) m.push_back(f(unit(-1.5f, 1.5f)));
		while(m.size() < 52) m.push_back(chance(10) ? 0 : f(unit(-1, 1)));
		set(KVGPU_ST_MATRIX_CLIP, m);
	}
	void material()
	{
		uint32_t raster = static_cast<uint32_t>(range(0, 2)) << KVGPU_RASTER_CULL_SHIFT;
		raster |= static_cast<uint32_t>(chance(70)) << KVGPU_RASTER_DEPTH_TEST_SHIFT | static_cast<uint32_t>(chance(70)) << KVGPU_RASTER_DEPTH_WRITE_SHIFT;
		raster |= static_cast<uint32_t>(chance(60) ? 3 : bits(3)) << KVGPU_RASTER_COMPARE_SHIFT | static_cast<uint32_t>(range(0, 5)) << KVGPU_RASTER_BLEND_SHIFT;
		raster |= static_cast<uint32_t>(chance(80) ? 15 : bits(4)) << KVGPU_RASTER_COLOR_MASK_SHIFT | static_cast<uint32_t>(chance(20)) << KVGPU_RASTER_OFFSET_SHIFT;
		uint32_t shade = static_cast<uint32_t>(bits(32));
		if(KV_FIELD(shade, KVGPU_SHADE_MIX) > 4) shade &= ~(4u << KVGPU_SHADE_MIX_SHIFT);
		if(chance(60)) shade &= ~((1u << KVGPU_SHADE_DITHER_SHIFT) | (7u << KVGPU_SHADE_KILL_TEX0_SHIFT));
		Words w = { raster, shade };
		for(int i = KVGPU_ST_COLOR; i <= KVGPU_ST_COVERAGE; ++i) w.push_back(static_cast<uint32_t>(bits(32)) & (i < KVGPU_ST_SPOT_AXIS ? 0x1fff1fffu : 0xffffffffu));
		for(int i = 0; i < 4; ++i) w[static_cast<size_t>(KVGPU_ST_SPOT_AXIS - KVGPU_ST_RASTER + i)] = static_cast<uint32_t>(range(-65536, 65536));
		w[KVGPU_ST_SPOT_SCALE - KVGPU_ST_RASTER] = static_cast<uint32_t>(range(1024, 1 << 18));
		set(KVGPU_ST_RASTER, w);
	}
	void texture(uint32_t unit_)
	{
		const uint32_t w = chance(70) ? 1u << range(0, 7) : static_cast<uint32_t>(range(1, 150)), h = chance(70) ? 1u << range(0, 7) : static_cast<uint32_t>(range(1, 150));
		uint32_t levels = 1;
		while((std::max(w, h) >> levels) != 0) ++levels;
		levels = static_cast<uint32_t>(range(1, static_cast<int>(levels)));
		uint32_t mode = static_cast<uint32_t>(bits(2)) | static_cast<uint32_t>(chance(40) ? bits(2) : 0) << KVGPU_TEX0_MODE_CLAMP_U_SHIFT | static_cast<uint32_t>(chance(20)) << KVGPU_TEX0_MODE_NEAREST_SHIFT |
			static_cast<uint32_t>(chance(20)) << KVGPU_TEX0_MODE_CUBE_SHIFT | static_cast<uint32_t>(chance(70) ? 0 : bits(6)) << KVGPU_TEX0_MODE_LOD_BIAS_SHIFT;
		Words s = { kUnit + kTextureAt, (w - 1) | ((h - 1) << 12) | ((levels - 1) << 24), mode, static_cast<uint32_t>(range(0, 1000)) };
		for(int i = 0; i < 12; ++i) s.push_back(static_cast<uint32_t>(range(0, 20000)));
		set(unit_ ? KVGPU_ST_TEX1_BASE : KVGPU_ST_TEX0_BASE, s);
	}
	void draw()
	{
		set(KVGPU_ST_VERTEX_BASE, { kUnit + kVertexAt + static_cast<uint32_t>(range(0, 100)), kUnit + kIndexAt + static_cast<uint32_t>(range(0, 200)), static_cast<uint32_t>(chance(99) ? 1024 : range(900, 1024)) });
		for(int n = range(1, 2); n > 0; --n) out.push_back(KVGPU_PKT_DRAW | static_cast<uint32_t>(3 * range(0, 40)));
	}
	void transfer(bool store) { out.push_back((store ? KVGPU_PKT_STORE : KVGPU_PKT_LOAD) | static_cast<uint32_t>(range(1, 3)) | static_cast<uint32_t>(bits(2)) << 2); }
	void list()
	{
		target();
		geometry();
		material();
		texture(0);
		texture(1);
		for(int n = range(1, 8); n > 0; --n)
		{
			if(chance(20)) geometry();
			if(chance(60)) material();
			if(chance(40)) texture(static_cast<uint32_t>(bits(1)));
			if(chance(10)) curve(static_cast<uint32_t>(range(0, 2)), static_cast<uint32_t>(bits(2)));
			if(chance(5)) curve(KVGPU_LUT_GAMMA, 0);
			if(chance(10)) transfer(false);
			if(chance(5)) out.push_back(KVGPU_PKT_CLEAR | static_cast<uint32_t>(bits(2)));
			if(chance(5)) { const uint32_t skip = static_cast<uint32_t>(range(0, 5)); out.push_back(KVGPU_PKT_NOP | skip); for(uint32_t i = 0; i < skip; ++i) out.push_back(static_cast<uint32_t>(bits(32))); }
			if(chance(10)) { out.push_back(KVGPU_PKT_FENCE | static_cast<uint32_t>(bits(1))); out.push_back(static_cast<uint32_t>(bits(32))); }
			draw();
			if(chance(20)) { transfer(true); out.push_back(KVGPU_PKT_INVALIDATE); } // textures and targets overlap
		}
		out.push_back(KVGPU_PKT_STORE | 3);
		out.push_back(KVGPU_PKT_STORE | 3 | static_cast<uint32_t>(bits(2)) << 2);
		out.push_back(KVGPU_PKT_INVALIDATE);
	}
	void all_state()
	{
		set(0, Words(128, 0));
		for(uint32_t t = 0; t < 4; ++t) for(uint32_t b = 0; b < (t == 3 ? 1u : 4u); ++b) curve(t, b);
	}
};

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 1000);
	long damaged = 0, failed = 0, words = 0, calls = 0;
	std::map<uint32_t, long> codes;
	const size_t bytes = kEnd * 64;
	kv::FlatMemory memory[2] = { { kBase, bytes }, { kBase, bytes } };
	std::unique_ptr<kv::Gpu> gpu[2];
	uint32_t tail = 0;
	bool first = true;
	// KVGPU_FROM=N starts near list N, with the lists that a full run has there.
	const long from = getenv("KVGPU_FROM") ? atol(getenv("KVGPU_FROM")) / 50 * 50 : 0;
	for(long n = 0; n < count; ++n)
	{
		if(n % 50 == 0)
		{
			// Other waiting times, other contents of the memory.
			kv::rtl_options.latency = range(2, 100);
			kv::rtl_options.stall = chance(30) ? 0 : range(5, 80);
			kv::rtl_options.seed = static_cast<uint32_t>(n + 1);
			uint32_t* m = reinterpret_cast<uint32_t*>(memory[0].data.get());
			for(size_t i = 0; i < bytes / 4; ++i) m[i] = static_cast<uint32_t>(bits(32));
			const float size = static_cast<float>(1 << range(0, 5));
			for(size_t i = kVertexAt * 16; i < kIndexAt * 16; ++i) m[i] = f(unit(-size, size));
			uint16_t* index = reinterpret_cast<uint16_t*>(m + kIndexAt * 16);
			for(int i = 0; i < (static_cast<int>(kTextureAt) - static_cast<int>(kIndexAt)) * 32; ++i) index[i] = static_cast<uint16_t>(chance(90) ? (i / 4 + range(0, 5)) % 1000 : range(0, 999));
			memcpy(memory[1].data.get(), m, bytes);
			for(int g = 0; g < 2; ++g)
			{
				gpu[g] = g ? kv::make_rtl_gpu(memory[1]) : kv::make_kv_gpu(memory[0]);
				gpu[g]->write_reg(KVGPU_REG_RING_BASE, kUnit + kRingAt);
				gpu[g]->write_reg(KVGPU_REG_RING_SIZE, kRing);
				gpu[g]->write_reg(KVGPU_REG_IRQ_ENABLE, 3);
				gpu[g]->write_reg(KVGPU_REG_CTRL, 1);
			}
			tail = 0; first = true;
		}
		Maker maker;
		if(first) { maker.all_state(); }
		else maker.list();
		Words list = maker.out;
		const bool damage = !first && chance(20);
		if(damage)
		{
			++damaged;
			const size_t at = static_cast<size_t>(range(0, static_cast<int>(list.size()) - 1));
			switch(range(0, 3))
			{
			case 0: list[at] = static_cast<uint32_t>(bits(32)); break;
			case 1: list[at] = static_cast<uint32_t>(bits(4)) << 24 | static_cast<uint32_t>(bits(12)); break;
			case 2: list[at] ^= 1u << range(0, 31); break;
			default: list.resize(at + 1); break;
			}
		}
		if(!first && chance(30))
		{
			// The same packets as a called list.
			++calls;
			for(auto& m : memory) m.write(kBase + kListAt * 64, &list[0], list.size() * 4);
			list = { KVGPU_PKT_CALL | static_cast<uint32_t>(list.size()), kUnit + kListAt };
		}
		list.push_back(KVGPU_PKT_FENCE | 1);
		list.push_back(static_cast<uint32_t>(n + 1));
		if(list.size() > kRing - 8) { printf("list too long\n"); return 1; }
		for(uint32_t w : list)
		{
			for(auto& m : memory) m.write(kBase + kRingAt * 64 + tail * 4, &w, 4);
			tail = (tail + 1) % kRing;
		}
		if(getenv("KVGPU_SHOW") && atol(getenv("KVGPU_SHOW")) == n) for(size_t i = 0; i < maker.out.size(); ++i) printf("%s%08x", i % 16 ? " " : "\n", maker.out[i]);
		words += static_cast<long>(list.size());
		if(n < from) { first = false; continue; }
		for(auto& g : gpu) { g->write_reg(KVGPU_REG_PERF_CTRL, 1); g->write_reg(KVGPU_REG_RING_TAIL, tail); }
		const uint32_t code = gpu[0]->read_reg(KVGPU_REG_ERROR_CODE), rtl_code = gpu[1]->read_reg(KVGPU_REG_ERROR_CODE);
		++codes[code];
		if(from) printf("list %ld: error %u and %u, info %08x and %08x\n", n, code, rtl_code, gpu[0]->read_reg(KVGPU_REG_ERROR_INFO), gpu[1]->read_reg(KVGPU_REG_ERROR_INFO));
		const bool late = code == KVGPU_ERR_INDEX || code == KVGPU_ERR_BUS;
		check(late ? rtl_code == KVGPU_ERR_INDEX || rtl_code == KVGPU_ERR_BUS : code == rtl_code, "error code", n);
		check(code != 0 || !late || gpu[0]->read_reg(KVGPU_REG_ERROR_INFO) == gpu[1]->read_reg(KVGPU_REG_ERROR_INFO), "error info", n);
		check(gpu[0]->read_reg(KVGPU_REG_FENCE) == gpu[1]->read_reg(KVGPU_REG_FENCE), "fence", n);
		check(gpu[0]->read_reg(KVGPU_REG_IRQ_STATUS) == gpu[1]->read_reg(KVGPU_REG_IRQ_STATUS), "interrupt status", n);
		check(gpu[1]->irq() == gpu[0]->irq(), "interrupt", n);
		if(code == 0)
		{
			check(gpu[0]->read_reg(KVGPU_REG_RING_HEAD) == gpu[1]->read_reg(KVGPU_REG_RING_HEAD), "head", n);
			for(uint32_t r : { KVGPU_REG_PERF_TRI_IN, KVGPU_REG_PERF_TRI_SETUP, KVGPU_REG_PERF_FRAGMENTS, KVGPU_REG_PERF_SHADED, KVGPU_REG_PERF_WRITTEN, KVGPU_REG_PERF_TEXELS }) check(gpu[0]->read_reg(r) == gpu[1]->read_reg(r), "counter", n);
			const bool same = memcmp(memory[0].data.get(), memory[1].data.get(), bytes) == 0;
			check(same, "memory", n);
			if(!same) memcpy(memory[1].data.get(), memory[0].data.get(), bytes);
			for(auto& g : gpu) g->write_reg(KVGPU_REG_IRQ_STATUS, 3);
		}
		else
		{
			// Start again. What an unfinished packet left behind is undefined.
			++failed;
			for(auto& g : gpu) g->write_reg(KVGPU_REG_CTRL, 3);
			tail = 0;
			memcpy(memory[1].data.get(), memory[0].data.get(), bytes);
			check(gpu[1]->read_reg(KVGPU_REG_STATUS) == 0 && gpu[1]->read_reg(KVGPU_REG_RING_HEAD) == 0 && gpu[1]->read_reg(KVGPU_REG_ERROR_CODE) == 0, "state after a reset", n);
			for(auto& m : memory) { static const uint32_t invalidate = KVGPU_PKT_INVALIDATE; m.write(kBase + kRingAt * 64, &invalidate, 4); }
			tail = 1;
			for(auto& g : gpu) g->write_reg(KVGPU_REG_RING_TAIL, tail);
		}
		first = false;
		if(tb::errors > 20) break;
		if(n % 100 == 99) { printf("%ld lists, %ld clocks\n", n + 1, kv::rtl_clocks); fflush(stdout); }
	}
	// A packet that takes too long: error TIMEOUT, then a reset and a healthy GPU.
	{
		Maker maker;
		maker.target();
		maker.out.push_back(KVGPU_PKT_STORE | 3);
		maker.out.push_back(KVGPU_PKT_STORE | 3);
		gpu[1]->write_reg(KVGPU_REG_CTRL, 3);
		for(int round = 0; round < 2; ++round)
		{
			gpu[1]->write_reg(KVGPU_REG_TIMEOUT, round ? 10000000 : 20);
			memory[1].write(kBase + kRingAt * 64, &maker.out[0], maker.out.size() * 4);
			gpu[1]->write_reg(KVGPU_REG_RING_TAIL, static_cast<uint32_t>(maker.out.size()));
			check(gpu[1]->read_reg(KVGPU_REG_ERROR_CODE) == (round ? 0u : KVGPU_ERR_TIMEOUT), "timeout", round);
			if(!round) gpu[1]->write_reg(KVGPU_REG_CTRL, 3);
		}
	}
	printf("random: %ld lists, %ld words, %ld called, %ld damaged, %ld ended with an error (", count, words, calls, damaged, failed);
	for(const auto& c : codes) if(c.first) printf(" %u: %ld", c.first, c.second);
	printf(" ), %ld clocks\n", kv::rtl_clocks);
	return tb::finish("random", count);
}
