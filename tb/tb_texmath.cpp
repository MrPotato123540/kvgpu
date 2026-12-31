// SPDX-License-Identifier: Apache-2.0
// kv_cube, kv_bcdec and kv_texfilter against the model.
#include <deque>

#include "Vtb_texmath.h"
#include "pack.h"
#include "tb.h"

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 300000);
	Vtb_texmath top;
	struct In { int d[3]; int format; uint8_t block[16]; uint8_t t[4][4]; int wu, wv; };
	std::deque<In> line;
	for(long i = 0; i < count + 20; ++i)
	{
		In in;
		const int size = tb::range(1, 17);
		for(int& d : in.d) d = tb::range(-(1 << size), 1 << size);
		if(tb::chance(10)) in.d[tb::range(0, 2)] = 0;
		if(tb::chance(10)) in.d[1] = in.d[0];
		if(tb::chance(10)) in.d[2] = -in.d[0];
		in.format = tb::range(1, 3);
		for(uint8_t& b : in.block) b = static_cast<uint8_t>(tb::bits(8));
		if(tb::chance(10)) memcpy(in.block + 2, in.block, 2);
		for(int k = 0; k < 16; ++k) in.t[k / 4][k % 4] = static_cast<uint8_t>(tb::chance(20) ? 255 * tb::range(0, 1) : tb::range(0, 255));
		in.wu = tb::chance(20) ? 0 : tb::range(0, 255); in.wv = tb::chance(20) ? 0 : tb::range(0, 255);
		tb::Packer d(reinterpret_cast<uint32_t*>(&top.d), 2);
		for(int v : in.d) d.put(static_cast<uint64_t>(static_cast<int64_t>(v)), 19);
		memcpy(&top.block[0], in.block, 16);
		memcpy(&top.t[0], in.t, 16);
		top.format = static_cast<uint8_t>(in.format); top.wu = static_cast<uint8_t>(in.wu); top.wv = static_cast<uint8_t>(in.wv);
		line.push_front(in);
		if(line.size() > 20) line.pop_back();
		top.clk = 0; top.eval();
		if(i >= 20)
		{
			kv::Triangle t = {};
			kv::Fragment f = {};
			for(int k = 0; k < 3; ++k) f.v[kv::kQx + k] = line[16].d[k] * 256;
			int face; uint32_t u, v;
			kv::cube_coordinates(t, f, face, u, v);
			tb::check(top.face == face && top.u == u && top.v == v, "cube", i);
			uint8_t rgba[16][4];
			kv::decode_block(line[5].format, line[5].block, rgba);
			tb::check(memcmp(rgba, &top.rgba[0], 64) == 0, "block", i);
			const In& s = line[6];
			const kv::Texel e = kv::filter_texels(s.t[0], s.t[1], s.t[2], s.t[3], s.wu, s.wv);
			for(int k = 0; k < 4; ++k) tb::check(((static_cast<uint64_t>(top.q) >> (13 * k)) & 8191) == static_cast<uint64_t>(e.c[k]), "filter", i);
		}
		top.clk = 1; top.eval();
	}
	return tb::finish("texmath", count);
}
