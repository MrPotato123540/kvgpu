// SPDX-License-Identifier: Apache-2.0
// The arithmetic of the geometry unit, bit exact. Numbers are IEEE-754 single
// precision patterns with these rules: round to nearest even, no denormals (a
// smaller result is +0), no infinities or NaN (exponent 255 reads as the
// largest finite number, overflow gives it), zero is always +0.
#ifndef KVGPU_FP_H
#define KVGPU_FP_H

#include <cstdint>
#include <cstring>

namespace kv {

typedef uint32_t f32;
const f32 kFpOne = 0x3f800000u, kFpHalf = 0x3f000000u, kFpMax = 0x7f7fffffu;

inline f32 fp(float v) { f32 r; memcpy(&r, &v, 4); return r; }
inline float to_float(f32 v) { float r; memcpy(&r, &v, 4); return r; }

inline f32 fp_read(f32 a)
{
	const uint32_t e = (a >> 23) & 255;
	if(e == 0) return 0;
	return e == 255 ? (a & 0x80000000u) | kFpMax : a;
}
inline bool fp_neg(f32 a) { return (a >> 31) != 0; }
inline int fp_exp(f32 a) { return static_cast<int>((a >> 23) & 255); }
inline uint32_t fp_man(f32 a) { return (a & 0x7fffffu) | 0x800000u; }
inline f32 fp_negate(f32 a) { return a == 0 ? 0 : a ^ 0x80000000u; }
inline f32 fp_abs(f32 a) { return a & 0x7fffffffu; }
inline f32 fp_scale2(f32 a, int n) // a * 2^n
{
	if(a == 0) return 0;
	const int e = fp_exp(a) + n;
	if(e <= 0) return 0;
	return e >= 255 ? (a & 0x80000000u) | kFpMax : (a & 0x807fffffu) | (static_cast<uint32_t>(e) << 23);
}

// m holds the significand with its leading one at bit 26 and three bits below
// the rounding position (guard, round, sticky).
inline f32 fp_round(bool neg, int e, uint32_t m)
{
	uint32_t r = m >> 3;
	if((m & 4) && ((m & 3) || (r & 1))) ++r;
	if(r >> 24) { r >>= 1; ++e; }
	if(e <= 0) return 0;
	const uint32_t s = neg ? 0x80000000u : 0;
	return e >= 255 ? s | kFpMax : s | (static_cast<uint32_t>(e) << 23) | (r & 0x7fffffu);
}

inline f32 fp_mul(f32 a, f32 b)
{
	a = fp_read(a); b = fp_read(b);
	if(a == 0 || b == 0) return 0;
	uint64_t p = static_cast<uint64_t>(fp_man(a)) * fp_man(b); // 2^46 .. 2^48
	int e = fp_exp(a) + fp_exp(b) - 127;
	if(p >> 47) ++e; else p <<= 1; // leading one at bit 47
	return fp_round(fp_neg(a) != fp_neg(b), e, static_cast<uint32_t>(p >> 21) | ((p & 0x1fffff) != 0));
}

inline f32 fp_add(f32 a, f32 b)
{
	a = fp_read(a); b = fp_read(b);
	if(fp_abs(a) < fp_abs(b)) { const f32 t = a; a = b; b = t; }
	if(b == 0) return a;
	int e = fp_exp(a);
	const int shift = e - fp_exp(b);
	uint32_t x = fp_man(a) << 3, y = fp_man(b) << 3;
	y = shift > 26 ? 1 : (y >> shift) | ((y & ((1u << shift) - 1)) != 0);
	if(fp_neg(a) != fp_neg(b))
	{
		x -= y;
		if(x == 0) return 0;
		while(!(x >> 26)) { x <<= 1; --e; }
	}
	else
	{
		x += y;
		if(x >> 27) { x = (x >> 1) | (x & 1); ++e; }
	}
	return fp_round(fp_neg(a), e, x);
}
inline f32 fp_sub(f32 a, f32 b) { return fp_add(a, fp_negate(fp_read(b))); }
inline bool fp_less(f32 a, f32 b) // a < b
{
	a = fp_read(a); b = fp_read(b);
	if(fp_neg(a) != fp_neg(b)) return fp_neg(a);
	return fp_neg(a) ? a > b : a < b;
}
// (a0 b0 + a1 b1) + (a2 b2 + a3 b3)
inline f32 fp_dot4(const f32* a, const f32* b)
{
	return fp_add(fp_add(fp_mul(a[0], b[0]), fp_mul(a[1], b[1])), fp_add(fp_mul(a[2], b[2]), fp_mul(a[3], b[3])));
}

// Integer to float, rounded towards zero. |v| < 2^62.
inline f32 fp_from_int(int64_t v)
{
	if(v == 0) return 0;
	const bool neg = v < 0;
	uint64_t m = static_cast<uint64_t>(neg ? -v : v);
	const int top = 63 - __builtin_clzll(m);
	m = top > 23 ? m >> (top - 23) : m << (23 - top);
	return (neg ? 0x80000000u : 0) | (static_cast<uint32_t>(127 + top) << 23) | (static_cast<uint32_t>(m) & 0x7fffffu);
}
// floor(a * 2^frac + 1/2), limited to a signed number of the given width.
inline int64_t fp_to_fixed(f32 a, int frac, int bits)
{
	a = fp_read(a);
	const int64_t limit = static_cast<int64_t>(1) << (bits - 1);
	if(a == 0) return 0;
	const int right = 150 - fp_exp(a) - frac; // result = man >> right
	int64_t v;
	if(right > 25) v = 0; // below 1/4
	else if(right <= 0) v = -right >= bits - 24 ? limit : static_cast<int64_t>(fp_man(a)) << -right;
	else
	{
		// Round the signed value, half goes up.
		const int64_t m = fp_neg(a) ? -static_cast<int64_t>(fp_man(a)) : static_cast<int64_t>(fp_man(a));
		v = (m + (static_cast<int64_t>(1) << (right - 1))) >> right;
		return v >= limit ? limit - 1 : v < -limit ? -limit : v;
	}
	if(fp_neg(a)) v = -v;
	return v >= limit ? limit - 1 : v < -limit ? -limit : v;
}

// x = 2^24 .. 2^25 - 1 stands for 1 .. 2. Returns about 2^49 / x, relative
// error below 2^-21.5.
struct RecipTable
{
	uint32_t t[1024];
	RecipTable() { for(uint32_t i = 0; i < 1024; ++i) { const uint32_t d = 2049 + 2 * i; t[i] = ((1u << 29) + d) / (2 * d); } }
};
inline const RecipTable& recip_table() { static const RecipTable table; return table; }
inline uint32_t recip(uint32_t x)
{
	const int64_t t = recip_table().t[(x >> 14) & 1023];
	const int64_t e = ((static_cast<int64_t>(1) << 41) - static_cast<int64_t>(x) * t) >> 14;
	return static_cast<uint32_t>((t << 8) + ((t * e) >> 19));
}

// x = 2^16 .. 2^18 - 1 stands for 1 .. 4. Returns about 2^17 / sqrt(x),
// relative error below 2^-15.
struct RsqrtTable
{
	uint32_t y[513];
	RsqrtTable()
	{
		for(uint32_t i = 0; i < 513; ++i)
		{
			const uint32_t p = i < 256 ? 256 + i : 2 * i;
			uint64_t lo = 0, hi = 1u << 19; // isqrt(2^44 / p)
			const uint64_t n = (static_cast<uint64_t>(1) << 44) / p;
			while(hi - lo > 1) { const uint64_t mid = (lo + hi) / 2; if(mid * mid <= n) lo = mid; else hi = mid; }
			y[i] = static_cast<uint32_t>((lo + 1) >> 1);
		}
	}
};
inline const RsqrtTable& rsqrt_table() { static const RsqrtTable table; return table; }
inline uint32_t rsqrt(uint32_t x)
{
	const bool upper = (x >> 17) != 0;
	const uint32_t i = upper ? 256 + ((x >> 9) & 255) : (x >> 8) & 255;
	const uint32_t frac = upper ? (x >> 1) & 255 : x & 255;
	const uint32_t* y = rsqrt_table().y;
	return y[i] - (((y[i] - y[i + 1]) * frac) >> 8);
}

// 1 / a. 1 / 0 is the largest number.
inline f32 fp_rcp(f32 a)
{
	a = fp_read(a);
	const f32 s = a & 0x80000000u;
	if(a == 0) return kFpMax;
	const uint32_t y = recip(fp_man(a) << 1); // 2^24 < y <= 2^25
	const int e = 253 - fp_exp(a);
	if(y >> 25) return e + 1 >= 255 ? s | kFpMax : e + 1 <= 0 ? 0 : s | (static_cast<uint32_t>(e + 1) << 23);
	return e >= 255 ? s | kFpMax : e <= 0 ? 0 : s | (static_cast<uint32_t>(e) << 23) | ((y >> 1) & 0x7fffffu);
}
// 1 / sqrt(a) for a >= 0, 17 significant bits. 0 for a = 0.
inline f32 fp_rsqrt(f32 a)
{
	a = fp_read(a);
	if(a == 0) return 0;
	const int e = fp_exp(a) - 127;
	const int k = e >> 1; // floor
	const uint32_t y = rsqrt(e & 1 ? fp_man(a) >> 6 : fp_man(a) >> 7); // 2^16 < y <= 2^17
	if(y >> 17) return static_cast<uint32_t>(127 - k) << 23;
	return (static_cast<uint32_t>(126 - k) << 23) | ((y << 7) & 0x7fffffu);
}

} // namespace kv
#endif
