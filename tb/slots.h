// SPDX-License-Identifier: Apache-2.0
// Collects what the geometry sends for a slot and compares it with a triangle
// of the model.
#ifndef KVGPU_TB_SLOTS_H
#define KVGPU_TB_SLOTS_H

#include "pack.h"
#include "tb.h"

namespace tb {

class Slots
{
public:
	void take_values(const uint32_t* v)
	{
		if(take(v, 32, 1))
		{
			Slot& s = slot_[take(v, 28, 4)];
			const int i = static_cast<int>(take(v, 25, 3));
			const uint64_t m = take(v, 0, 25);
			s.m[i] = kv::Mini{ ((m >> 24) & 1) != 0, static_cast<int>(static_cast<int64_t>(m << 40) >> 52), static_cast<uint32_t>(m & 4095) };
			s.have[13 + i] = true;
		}
		if(take(v, 118, 1))
		{
			Slot& s = slot_[take(v, 114, 4)];
			for(int i = 0; i < 3; ++i) s.q[i] = static_cast<uint32_t>(take(v, 42 + 24 * i, 24));
			s.s_exp = static_cast<int>(static_cast<int64_t>(take(v, 33, 9) << 55) >> 55);
			s.have[19] = true;
		}
		if(take(v, 211, 1))
		{
			Slot& s = slot_[take(v, 207, 4)];
			const int i = static_cast<int>(take(v, 203, 4));
			for(int k = 0; k < 3; ++k) s.a[i][k] = static_cast<uint32_t>(take(v, 119 + 32 * k, k == 2 ? 20 : 32));
			s.have[i] = true;
		}
	}
	void compare(const kv::Triangle& t, const uint32_t* edges_got, int slot, long at)
	{
		uint32_t edges[(kEdgeBits + 31) / 32];
		Packer p(edges, (kEdgeBits + 31) / 32);
		put_edges(p, t);
		check(memcmp(edges, edges_got, sizeof(edges)) == 0, "edges", at);
		check(slot == (at & 15), "slot", at);
		Slot& s = slot_[slot];
		for(bool& h : s.have) { check(h, "value missing", at); h = false; }
		for(int i = 0; i < 13; ++i)
		{
			uint32_t want[3];
			Packer a(want, 3);
			a.put(static_cast<uint64_t>(t.a[i].e), 9); a.put(static_cast<uint64_t>(t.a[i].m2), 25); a.put(static_cast<uint64_t>(t.a[i].m1), 25); a.put(static_cast<uint64_t>(t.a[i].m0), 25);
			check(memcmp(want, s.a[i], 12) == 0, "attribute", at);
		}
		bool any = false;
		for(int i = 0; i < 3; ++i) { check(s.q[i] == t.q[i], "1/w", at); any = any || t.q[i]; }
		check(!any || s.s_exp == t.s_exp, "scale of 1/w", at);
		const kv::Mini* const m[6] = { &t.gux, &t.guy, &t.gvx, &t.gvy, &t.gsx, &t.gsy };
		for(int i = 0; i < 6; ++i) check(m[i]->m == s.m[i].m && (m[i]->m == 0 || (m[i]->neg == s.m[i].neg && m[i]->e == s.m[i].e)), "slope", at);
	}

private:
	struct Slot { uint32_t a[13][3], q[3]; int s_exp; kv::Mini m[6]; bool have[20]; } slot_[16] = {};
};

} // namespace tb
#endif
