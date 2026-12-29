// kv_frag against the model's shade().
#include <algorithm>
#include <deque>

#include "Vtb_frag.h"
#include "pack.h"
#include "triangles.h"

struct Expected { uint64_t pixel; bool kept; uint32_t rgba; };

// A curve of 256 entries between 0 and 65535.
static void curve(uint32_t* entry)
{
	int from = tb::range(0, 65535);
	const int step = 1 << tb::range(0, 14);
	for(int i = 0; i < 256; ++i)
	{
		const int to = std::max(0, std::min(65535, from + tb::range(-step, step)));
		entry[i] = static_cast<uint32_t>(from) | (static_cast<uint32_t>(to - from) << 16);
		from = to;
	}
}

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 300000);
	Vtb_frag top;
	std::deque<Expected> expected;
	long at = 0, kept = 0;
	auto tick = [&]() {
		top.clk = 0; top.eval();
		if(top.out_valid)
		{
			const Expected e = expected.front();
			expected.pop_front();
			tb::check(tb::take(&top.out[0], 33, 48) == e.pixel, "pixel", at);
			tb::check(((top.out[1] & 1) == 0) == e.kept, "drop", at);
			if(e.kept) { tb::check(top.out[0] == e.rgba, "color", at); ++kept; }
			++at;
		}
		top.clk = 1; top.eval();
	};
	kv::State state = {};
	top.rst = 1; tick(); tick(); top.rst = 0;
	int slot = 0;
	bool first = true;
	for(long sent = 0; sent < count;)
	{
		if(first || tb::chance(5))
		{
			top.in_valid = 0;
			while(!expected.empty()) tick();
			const bool tables = first || tb::chance(10);
			kv::State next = {};
			memcpy(next.lut, state.lut, sizeof(next.lut));
			state = next;
			if(tables)
			{
				for(int t = 0; t < 4; ++t) for(int b = 0; b < (t == 3 ? 1 : 4); ++b) curve(&state.lut[t][256 * b]);
				for(int t = 0; t < 4; ++t)
					for(int i = 0; i < (t == 3 ? 256 : 1024); ++i)
					{
						top.lut_we = 1; top.lut_table = static_cast<uint8_t>(t); top.lut_addr = static_cast<uint16_t>(i); top.lut_data = state.lut[t][i];
						tick();
					}
				top.lut_we = 0;
			}
			tb::random_target(state);
			uint32_t& s = state.w[KVGPU_ST_SHADE];
			s = static_cast<uint32_t>(tb::bits(32));
			if(KV_FIELD(s, KVGPU_SHADE_MIX) > 4) s &= ~(4u << KVGPU_SHADE_MIX_SHIFT);
			if(tb::chance(50)) s = (s & ~(3u << KVGPU_SHADE_MODE_SHIFT)) | (1u << KVGPU_SHADE_LIGHT_SHIFT);
			for(int i = KVGPU_ST_COLOR; i <= KVGPU_ST_COVERAGE; ++i) state.w[i] = static_cast<uint32_t>(tb::bits(32));
			if(tb::chance(70)) for(int i = 0; i < 2; ++i) { state.w[KVGPU_ST_COLOR + i] &= 0x1fff1fff; state.w[KVGPU_ST_AMBIENT + i] &= 0x0fff0fff; state.w[KVGPU_ST_LIGHT + i] &= 0x1fff1fff; }
			// A spot that points somewhere useful.
			for(int i = 0; i < 3; ++i) state.w[KVGPU_ST_SPOT_AXIS + i] = static_cast<uint32_t>(tb::range(-65536, 65536));
			state.w[KVGPU_ST_SPOT_COS] = static_cast<uint32_t>(tb::range(-65536, 65536));
			state.w[KVGPU_ST_SPOT_SCALE] = static_cast<uint32_t>(tb::range(1024, 1 << tb::range(11, 23)));
			tb::Packer st(&top.st[0], 128);
			for(uint32_t w : state.w) st.put(w, 32);
			first = false;
			tick();
		}
		kv::Triangle t;
		if(!tb::random_triangle(state, t)) continue;
		slot = (slot + 1) & 15;
		if(slot % 8 == 0) { top.in_valid = 0; for(int i = 0; i < 10; ++i) tick(); }
		tb::Packer a(&top.tri_a[0], (13 * tb::kAttributeBits + 31) / 32);
		tb::put_attributes(a, t);
		top.tri_slot = static_cast<uint8_t>(slot);
		top.tri_we = 1; top.in_valid = 0; tick(); top.tri_we = 0;
		std::vector<kv::Pixel> pixels;
		kv::rasterize(t, pixels);
		const size_t step = 1 + pixels.size() / 60;
		for(size_t i = tb::bits(3); i < pixels.size(); i += step)
		{
			const kv::Pixel& p = pixels[i];
			const kv::Fragment f = kv::interpolate(state, t, p);
			kv::Texel texel[2];
			for(kv::Texel& x : texel) for(int& c : x.c) c = tb::chance(20) ? 4096 * tb::range(0, 1) : tb::range(0, 4096);
			Expected e;
			e.pixel = (static_cast<uint64_t>(slot) << 43) | (static_cast<uint64_t>(p.x) << 33) | (static_cast<uint64_t>(p.y) << 24) | p.z;
			e.kept = kv::shade(state, t, f, texel[0], texel[1], e.rgba);
			expected.push_back(e);
			tb::Packer v(&top.in_v[0], 11), t0(reinterpret_cast<uint32_t*>(&top.in_t0), 2), t1(reinterpret_cast<uint32_t*>(&top.in_t1), 2);
			for(int k = 0; k < kv::kAttributes; ++k) v.put(static_cast<uint64_t>(static_cast<int64_t>(f.v[k])), 27);
			for(int k = 0; k < 4; ++k) { t0.put(static_cast<uint64_t>(texel[0].c[k]), 13); t1.put(static_cast<uint64_t>(texel[1].c[k]), 13); }
			top.in = e.pixel;
			top.in_valid = 1; tick(); ++sent;
			if(tb::chance(5)) { top.in_valid = 0; tick(); }
		}
		top.in_valid = 0;
	}
	while(!expected.empty()) tick();
	printf("frag: %ld of %ld pixels kept\n", kept, at);
	return tb::finish("frag", at);
}
