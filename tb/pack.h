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

const int kEdgeBits = 38 + 3 + 3 * 44 + 6 * 21 + 3 * 56, kMiniBits = 25, kWeightBits = 72 + 9 + 6 * kMiniBits, kAttributeBits = 84;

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
inline void put_weights(Packer& p, const kv::Triangle& t)
{
	for(const kv::Mini* m : { &t.gsy, &t.gsx, &t.gvy, &t.gvx, &t.guy, &t.gux }) put_mini(p, *m);
	p.put(static_cast<uint64_t>(t.s_exp), 9);
	for(int i = 0; i < 3; ++i) p.put(t.q[i], 24);
}
inline void put_attributes(Packer& p, const kv::Triangle& t)
{
	for(int i = 0; i < kv::kAttributes; ++i)
	{
		p.put(static_cast<uint64_t>(t.a[i].e), 9);
		p.put(static_cast<uint64_t>(t.a[i].m2), 25);
		p.put(static_cast<uint64_t>(t.a[i].m1), 25);
		p.put(static_cast<uint64_t>(t.a[i].m0), 25);
	}
}

} // namespace tb
#endif
