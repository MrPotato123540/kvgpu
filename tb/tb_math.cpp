// SPDX-License-Identifier: Apache-2.0
// kv_fp_mul, kv_fp_add, kv_recip and kv_rsqrt against model/fp.h.
#include <deque>

#include "../model/fp.h"
#include "Vtb_math.h"
#include "tb.h"

static uint32_t number()
{
	uint32_t v = static_cast<uint32_t>(tb::bits(32));
	switch(tb::range(0, 7))
	{
	case 0: return v & 0x80000000u;                                                    // zero
	case 1: return (v & 0x807fffffu) | (static_cast<uint32_t>(tb::range(0, 2)) << 23);     // smallest
	case 2: return (v & 0x807fffffu) | (static_cast<uint32_t>(tb::range(253, 255)) << 23); // largest
	case 3: case 4: return (v & 0x807fffffu) | (static_cast<uint32_t>(tb::range(120, 134)) << 23);
	default: return v;
	}
}

int main(int argc, char** argv)
{
	const long count = tb::count(argc, argv, 1000000);
	Vtb_math top;
	struct In { uint32_t a, b, rx, sx; };
	std::deque<In> line;
	auto at = [&line](size_t latency) -> const In& { return line[latency]; };
	for(long i = 0; i < count; ++i)
	{
		In in;
		in.a = number();
		in.b = tb::chance(20) ? in.a ^ (tb::bits(2) << 30) ^ tb::bits(3) : number(); // cancellation
		in.rx = (1u << 24) | static_cast<uint32_t>(tb::bits(24));
		in.sx = static_cast<uint32_t>(tb::range(1 << 16, (1 << 18) - 1));
		top.a = in.a; top.b = in.b; top.rx = in.rx; top.sx = in.sx;
		line.push_front(in);
		if(line.size() > 16) line.pop_back();
		top.clk = 0; top.eval();
		if(i >= 16)
		{
			tb::check(top.mul == kv::fp_mul(at(5).a, at(5).b), "mul", i);
			tb::check(top.add == kv::fp_add(at(6).a, at(6).b), "add", i);
			tb::check(top.ry == kv::recip(at(10).rx), "recip", i);
			tb::check(top.sy == kv::rsqrt(at(4).sx), "rsqrt", i);
		}
		top.clk = 1; top.eval();
	}
	return tb::finish("math", count);
}
