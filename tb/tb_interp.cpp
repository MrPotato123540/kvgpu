// kv_interp against the model's interpolate().
#include <algorithm>
#include <deque>

#include "Vtb_interp.h"
#include "pack.h"
#include "triangles.h"

struct Expected { uint64_t pixel; kv::Fragment f; };

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 200000);
	Vtb_interp top;
	std::deque<Expected> expected;
	long at = 0;
	auto tick = [&]() {
		top.clk = 0; top.eval();
		if(top.out_valid)
		{
			const Expected e = expected.front();
			expected.pop_front();
			tb::check(e.pixel == static_cast<uint64_t>(top.out), "pixel", at);
			for(int i = 0; i < kv::kAttributes; ++i)
				tb::check(tb::take(&top.out_v[0], 27 * i, 27) == (static_cast<uint32_t>(e.f.v[i]) & 0x7ffffff), "attribute", at);
			const int lod = static_cast<int>(top.out_lod << 20) >> 20;
			tb::check(lod == std::max(-2048, std::min(2047, e.f.lod)), "level", at);
			++at;
		}
		top.clk = 1; top.eval();
	};
	kv::State state = {};
	top.rst = 1; tick(); tick(); top.rst = 0;
	int slot = 0;
	for(long sent = 0; sent < count;)
	{
		if(tb::chance(2))
		{
			top.in_valid = 0;
			while(!expected.empty()) tick();
			state = kv::State();
			tb::random_target(state);
			state.w[KVGPU_ST_TEX0_SIZE] = static_cast<uint32_t>(tb::bits(tb::range(1, 12)) | (tb::bits(tb::range(1, 12)) << 12));
			top.tex0_w = state.w[KVGPU_ST_TEX0_SIZE] & 4095;
			top.tex0_h = (state.w[KVGPU_ST_TEX0_SIZE] >> 12) & 4095;
			tick(); tick();
		}
		kv::Triangle t;
		if(!tb::random_triangle(state, t)) continue;
		slot = (slot + 1) & 15;
		if(slot % 8 == 0) { top.in_valid = 0; while(!expected.empty()) tick(); } // slots free again
		tb::Packer w(&top.tri_weights[0], (tb::kWeightBits + 31) / 32), a(&top.tri_a[0], (13 * tb::kAttributeBits + 31) / 32);
		tb::put_weights(w, t);
		tb::put_attributes(a, t);
		top.tri_slot = static_cast<uint8_t>(slot);
		top.tri_we = 1; top.in_valid = 0; tick(); top.tri_we = 0;
		std::vector<kv::Pixel> pixels;
		kv::rasterize(t, pixels);
		const size_t step = 1 + pixels.size() / 100;
		for(size_t i = tb::bits(3); i < pixels.size(); i += step)
		{
			const kv::Pixel& p = pixels[i];
			Expected e;
			e.pixel = (static_cast<uint64_t>(slot) << 43) | (static_cast<uint64_t>(p.x) << 33) | (static_cast<uint64_t>(p.y) << 24) | p.z;
			e.f = kv::interpolate(state, t, p);
			expected.push_back(e);
			tb::Packer edges(&top.in_e[0], 5);
			for(int k = 0; k < 3; ++k) edges.put(static_cast<uint64_t>(t.e[k] + t.ex[k] * p.x + t.ey[k] * p.y), 43);
			top.in = e.pixel;
			top.in_valid = 1;
			tick();
			if(tb::chance(5)) { top.in_valid = 0; tick(); }
			++sent;
		}
		top.in_valid = 0;
	}
	while(!expected.empty()) tick();
	return tb::finish("interp", at);
}
