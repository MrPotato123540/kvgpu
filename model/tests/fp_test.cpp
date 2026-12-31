// SPDX-License-Identifier: Apache-2.0
// The floating point unit against the host's, and the accuracy of the tables.
#include "../fp.h"

#include <cmath>
#include <cstdio>
#include <random>

using namespace kv;

static int failures = 0;
static void check(bool ok, const char* what, f32 a, f32 b, f32 got, f32 want)
{
	if(!ok && ++failures < 20) printf("FAILED %s %08x %08x: got %08x want %08x\n", what, a, b, got, want);
}

int main()
{
	std::mt19937_64 rng(1);
	double worst_rcp = 0, worst_rsqrt = 0;
	for(int i = 0; i < 20000000; ++i)
	{
		const uint64_t r = rng();
		f32 a = static_cast<f32>(r), b = static_cast<f32>(r >> 32);
		if(i & 1) b = (b & 0x807fffffu) | (((fp_exp(a) + static_cast<int>(r >> 40) % 30 - 15) & 255) << 23);
		if(i % 16 == 3) b = a ^ 0x80000000u ^ (static_cast<uint32_t>(r >> 50) & 15);
		if(fp_exp(a) == 255 || fp_exp(b) == 255) continue;
		a = fp_read(a); b = fp_read(b);
		const f32 m = fp(to_float(a) * to_float(b)), s = fp(to_float(a) + to_float(b));
		// The host rounds denormals differently, so leave out its smallest exponent.
		if(fp_exp(m) > 1 && fp_exp(m) < 255) check(fp_mul(a, b) == m, "mul", a, b, fp_mul(a, b), m);
		if(fp_exp(s) > 1 && fp_exp(s) < 255) check(fp_add(a, b) == s, "add", a, b, fp_add(a, b), s);
		if(s << 1 == 0) check(fp_add(a, b) == 0, "add zero", a, b, fp_add(a, b), 0);
		if(fp_exp(a) > 2 && fp_exp(a) < 252)
		{
			worst_rcp = std::fmax(worst_rcp, std::fabs(to_float(fp_rcp(a)) * static_cast<double>(to_float(a)) - 1));
			const f32 p = fp_abs(a);
			worst_rsqrt = std::fmax(worst_rsqrt, std::fabs(to_float(fp_rsqrt(p)) * std::sqrt(static_cast<double>(to_float(p))) - 1));
		}
		const double exact = std::floor(static_cast<double>(to_float(a)) * 256 + 0.5);
		const int64_t f = fp_to_fixed(a, 8, 20), want = exact > 524287 ? 524287 : exact < -524288 ? -524288 : static_cast<int64_t>(exact);
		check(f == want, "fixed", a, 0, static_cast<f32>(f), static_cast<f32>(want));
		const int64_t n = static_cast<int64_t>(r) >> 20;
		check(std::fabs(to_float(fp_from_int(n)) - static_cast<double>(n)) <= std::fabs(static_cast<double>(n)) * 1.2e-7, "int", static_cast<f32>(n), 0, fp_from_int(n), 0);
	}
	printf("worst relative error: 1/a 2^%.1f, 1/sqrt(a) 2^%.1f\n%d failures\n", std::log2(worst_rcp), std::log2(worst_rsqrt), failures);
	return failures != 0 || worst_rcp > std::pow(2, -21.5) || worst_rsqrt > std::pow(2, -15);
}
