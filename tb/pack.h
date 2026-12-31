// SPDX-License-Identifier: Apache-2.0
// Fills the packed records of rtl/kv_types_pkg.sv from the model's structures.
#ifndef KVGPU_TB_PACK_H
#define KVGPU_TB_PACK_H

#include <cstdint>
#include <cstring>

#include "../model/kvmodel.h"

namespace tb {

// Fields go in from the last member of a packed struct to the first.
class Packer
{
public:
	Packer(uint32_t* words, int count) : words_(words) { memset(words, 0, static_cast<size_t>(count) * 4); }
	void put(uint64_t v, int bits)
	{
		for(int i = 0; i < bits; ++i, ++at_) if((v >> i) & 1) words_[at_ / 32] |= 1u << (at_ % 32);
	}
	int bits() const { return at_; }

private:
	uint32_t* words_;
	int at_ = 0;
};
inline uint64_t take(const uint32_t* words, int at, int bits)
{
	uint64_t v = 0;
	for(int i = 0; i < bits; ++i) v |= static_cast<uint64_t>((words[(at + i) / 32] >> ((at + i) % 32)) & 1) << i;
	return v;
}

const int kEdgeBits = 38 + 3 + 3 * 44 + 6 * 21 + 3 * 56, kMiniBits = 25, kAttributeBits = 84;

inline void put_edges(Packer& p, const kv::Triangle& t)
{
	const int x = t.box.x0 & ~7, y = t.box.y0;
	p.put(static_cast<uint64_t>(t.zy), 56);
	p.put(static_cast<uint64_t>(t.zx), 56);
	p.put(static_cast<uint64_t>(t.z + t.zx * x + t.zy * y), 56);
	for(int i = 0; i < 3; ++i) p.put(static_cast<uint64_t>(-t.ex[i] >> 8), 21);
	for(int i = 0; i < 3; ++i) p.put(static_cast<uint64_t>(t.ey[i] >> 8), 21);
	for(int i = 0; i < 3; ++i) p.put(static_cast<uint64_t>(t.e[i] + t.ex[i] * x + t.ey[i] * y), 44);
	for(int i = 0; i < 3; ++i) p.put(t.bias[i] ? 1 : 0, 1);
	p.put(static_cast<uint64_t>(t.box.y1), 9);
	p.put(static_cast<uint64_t>(t.box.y0), 9);
	p.put(static_cast<uint64_t>(t.box.x1), 10);
	p.put(static_cast<uint64_t>(t.box.x0), 10);
}
inline void put_mini(Packer& p, const kv::Mini& m) { p.put(m.m, 12); p.put(static_cast<uint64_t>(m.e), 12); p.put(m.neg, 1); }
// The triangle's values as `count` transfers of the values bus.
const int kBusBits = 1 + 4 + 4 + kAttributeBits + 1 + 4 + 81 + 1 + 4 + 3 + kMiniBits, kBusTransfers = kv::kAttributes;
inline void put_values(Packer& p, const kv::Triangle& t, int slot, int transfer)
{
	const kv::Mini* const slopes[6] = { &t.gux, &t.guy, &t.gvx, &t.gvy, &t.gsx, &t.gsy };
	const int m = transfer % 6;
	put_mini(p, *slopes[m]);
	p.put(static_cast<uint64_t>(m), 3);
	p.put(static_cast<uint64_t>(slot), 4);
	p.put(transfer < 6, 1);
	p.put(static_cast<uint64_t>(t.s_exp), 9);
	for(int i = 0; i < 3; ++i) p.put(t.q[i], 24);
	p.put(static_cast<uint64_t>(slot), 4);
	p.put(transfer == 0, 1);
	p.put(static_cast<uint64_t>(t.a[transfer].e), 9);
	p.put(static_cast<uint64_t>(t.a[transfer].m2), 25);
	p.put(static_cast<uint64_t>(t.a[transfer].m1), 25);
	p.put(static_cast<uint64_t>(t.a[transfer].m0), 25);
	p.put(static_cast<uint64_t>(transfer), 4);
	p.put(static_cast<uint64_t>(slot), 4);
	p.put(1, 1);
}
template<class Top, class Tick> void send_values(Top& top, Tick&& tick, const kv::Triangle& t, int slot)
{
	for(int i = 0; i < kBusTransfers; ++i)
	{
		Packer p(&top.values[0], (kBusBits + 31) / 32);
		put_values(p, t, slot, i);
		tick();
	}
	Packer(&top.values[0], (kBusBits + 31) / 32);
}

} // namespace tb
#endif
