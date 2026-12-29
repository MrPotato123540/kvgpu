// kv_tex against the model's sampling, with a memory that answers late.
#include <algorithm>
#include <deque>

#include "Vtb_tex.h"
#include "pack.h"
#include "tb.h"

// Memory without end: the content of a word is a function of its address.
static void memory_word(uint64_t addr16, uint32_t out[4])
{
	uint64_t h = addr16 * 0x9e3779b97f4a7c15ull + 0x123456789ull;
	for(int i = 0; i < 2; ++i)
	{
		h ^= h >> 29; h *= 0xbf58476d1ce4e5b9ull; h ^= h >> 32;
		out[2 * i] = static_cast<uint32_t>(h); out[2 * i + 1] = static_cast<uint32_t>(h >> 32);
	}
}

static kv::Texel sample(const kv::State& s, const kv::TexRequest& r)
{
	const kv::TexFootprint f = kv::texture_footprint(s, r);
	const uint32_t format = KV_FIELD(s.w[r.unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE], KVGPU_TEX0_MODE_FORMAT);
	uint8_t t[4][4];
	for(int i = 0; i < 4; ++i)
	{
		const int x = f.x[i & 1], y = f.y[i >> 1];
		const uint64_t addr = kv::texture_block_address(s, r.unit, r.face, f.level, x >> 2, y >> 2) & 0xffffffffffull;
		uint32_t words[16];
		for(uint64_t k = 0; k < 4; ++k) memory_word((addr >> 4) + k, words + 4 * k);
		uint8_t rgba[16][4];
		kv::decode_block(static_cast<int>(format), reinterpret_cast<uint8_t*>(words) + (addr & 15), rgba);
		memcpy(t[i], rgba[(y & 3) * 4 + (x & 3)], 4);
	}
	return kv::filter_texels(t[0], t[1], t[2], t[3], f.wu, f.wv);
}

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 200000);
	Vtb_tex top;
	struct Expected { kv::Texel t[2]; };
	struct Word { long due; uint64_t addr; };
	std::deque<Expected> expected;
	std::deque<Word> bus;
	long now = 0, at = 0, quiet = 0, misses = 0, texels = 0, last_due = 0;
	int room = 128, stall = 0, delay = 40;
	bool have = false;
	auto tick = [&]() {
		top.out_ready = !tb::chance(stall);
		top.req_ready = !tb::chance(stall);
		top.rsp_valid = 0;
		if(!bus.empty() && bus.front().due <= now && !tb::chance(stall / 2))
		{
			top.rsp_valid = 1;
			memory_word(bus.front().addr, &top.rsp_data[0]);
			bus.pop_front();
		}
		top.clk = 0; top.eval();
		if(top.taken) ++room;
		misses += top.count_miss; texels += top.count_texel;
		if(top.req_valid && top.req_ready)
		{
			last_due = std::max(last_due, now + delay + tb::range(0, 20));
			for(uint64_t i = 0; i <= top.req_len; ++i) bus.push_back(Word{ last_due, top.req_addr + i });
		}
		if(top.out_valid && top.out_ready)
		{
			if(expected.empty()) tb::check(false, "texel nobody asked for", at);
			else
				for(int i = 0; i < 4; ++i)
				{
					tb::check(((static_cast<uint64_t>(top.out_t0) >> (13 * i)) & 8191) == static_cast<uint64_t>(expected.front().t[0].c[i]), "texture 0", at);
					tb::check(((static_cast<uint64_t>(top.out_t1) >> (13 * i)) & 8191) == static_cast<uint64_t>(expected.front().t[1].c[i]), "texture 1", at);
				}
			if(!expected.empty()) expected.pop_front();
			++at; quiet = 0;
		}
		if(++quiet > 100000 && have) { fprintf(stderr, "no answer for 100000 clocks after %ld pixels\n", at); exit(1); }
		top.clk = 1; top.eval();
		++now;
	};
	top.rst = 1; tick(); tick(); top.rst = 0;
	while(at < count)
	{
		// A new pair of textures.
		have = false;
		kv::State s = {};
		uint32_t shade = 0;
		const int which = tb::range(1, 3);
		tb::Packer st(&top.st[0], 128);
		shade |= static_cast<uint32_t>(which) << KVGPU_SHADE_TEX0_SHIFT;
		s.w[KVGPU_ST_SHADE] = shade;
		for(int unit = 0; unit < 2; ++unit)
		{
			const bool power = tb::chance(60);
			const uint32_t w = power ? 1u << tb::range(0, 10) : static_cast<uint32_t>(tb::range(1, 1 << tb::range(1, 12)));
			const uint32_t h = power ? 1u << tb::range(0, 10) : static_cast<uint32_t>(tb::range(1, 1 << tb::range(1, 12)));
			int levels = 1;
			while((std::max(w, h) >> levels) != 0 && levels < 12) ++levels;
			levels = tb::range(1, levels);
			uint32_t mode = static_cast<uint32_t>(tb::bits(2)) | (tb::chance(40) ? static_cast<uint32_t>(tb::bits(2)) << KVGPU_TEX0_MODE_CLAMP_U_SHIFT : 0) |
				(tb::chance(20) ? 1u << KVGPU_TEX0_MODE_NEAREST_SHIFT : 0) | (static_cast<uint32_t>(tb::chance(70) ? 0 : tb::bits(6)) << KVGPU_TEX0_MODE_LOD_BIAS_SHIFT);
			if(unit == 0 && tb::chance(20)) mode |= 1u << KVGPU_TEX0_MODE_CUBE_SHIFT;
			s.w[unit ? KVGPU_ST_TEX1_BASE : KVGPU_ST_TEX0_BASE] = static_cast<uint32_t>(tb::bits(32));
			s.w[unit ? KVGPU_ST_TEX1_SIZE : KVGPU_ST_TEX0_SIZE] = (w - 1) | ((h - 1) << 12) | (static_cast<uint32_t>(levels - 1) << 24);
			s.w[unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE] = mode;
			for(int l = 0; l < 12; ++l) s.w[(unit ? KVGPU_ST_TEX1_LEVEL : KVGPU_ST_TEX0_LEVEL) + l] = static_cast<uint32_t>(tb::bits(24));
		}
		s.w[KVGPU_ST_TEX0_FACE] = static_cast<uint32_t>(tb::bits(24));
		for(uint32_t w : s.w) st.put(w, 32);
		if(tb::chance(30)) { top.flush = 1; tick(); top.flush = 0; tick(); while(top.flushing) tick(); }
		have = true;
		stall = tb::chance(60) ? 0 : tb::range(0, 70);
		delay = tb::range(5, 120);
		int slot = 0, e[2] = { 0, 0 };
		int32_t v[5] = {}, step[5] = {};
		int lod = 0, lod_step = 0;
		for(int n = tb::range(500, 3000), left = 0; n > 0; --n, --left)
		{
			if(left == 0)
			{
				// A run of pixels along a line.
				left = tb::range(1, 200);
				slot = (slot + 1) & 15;
				if(slot % 8 == 0) { top.in_valid = 0; for(int i = 0; i < 20; ++i) tick(); }
				for(int& x : e) x = tb::chance(5) ? tb::range(-127, 127) : tb::range(-4, 5);
				for(int i = 0; i < 5; ++i)
				{
					v[i] = tb::range(-(1 << 24), 1 << 24);
					step[i] = tb::range(-1, 1) * (tb::range(0, 1 << tb::range(1, 21)));
				}
				lod = tb::range(-300, 800); lod_step = tb::range(-3, 3);
				top.tri_slot = static_cast<uint8_t>(slot); top.tri_eu = static_cast<uint16_t>(e[0] & 511); top.tri_ev = static_cast<uint16_t>(e[1] & 511);
				top.tri_we = 1; top.in_valid = 0; tick(); top.tri_we = 0;
			}
			while(room == 0) { top.in_valid = 0; tick(); }
			tb::Packer values(&top.in_v[0], 5);
			kv::Fragment f = {};
			kv::Triangle t = {};
			for(int i = 0; i < 5; ++i) { values.put(static_cast<uint64_t>(static_cast<int64_t>(v[i])), 27); f.v[kv::kU + i] = v[i]; }
			f.lod = lod;
			Expected x = { { { { 4096, 4096, 4096, 4096 } }, { { 4096, 4096, 4096, 4096 } } } };
			for(int unit = 0; unit < 2; ++unit)
			{
				if(!((which >> unit) & 1)) continue;
				const uint32_t mode = s.w[unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE];
				kv::TexRequest r = { unit, 0, kv::texture_coordinate(v[0], e[0], KV_FIELD(mode, KVGPU_TEX0_MODE_CLAMP_U) != 0),
					kv::texture_coordinate(v[1], e[1], KV_FIELD(mode, KVGPU_TEX0_MODE_CLAMP_V) != 0), lod };
				if(unit == 0 && KV_FIELD(mode, KVGPU_TEX0_MODE_CUBE)) { kv::cube_coordinates(t, f, r.face, r.u, r.v); r.lod = -4096; }
				x.t[unit] = sample(s, r);
			}
			expected.push_back(x);
			top.in_slot = static_cast<uint8_t>(slot);
			top.in_lod = static_cast<uint16_t>(lod & 4095);
			top.in_valid = 1; --room; tick(); top.in_valid = 0;
			for(int i = 0; i < 5; ++i) if(std::abs(static_cast<long>(v[i]) + step[i]) <= (1 << 24)) v[i] += step[i];
			lod += lod_step;
		}
		while(!expected.empty()) tick();
	}
	printf("tex: %ld texels, %ld blocks missed, %ld clocks\n", texels, misses, now);
	return tb::finish("tex", at);
}
