// SPDX-License-Identifier: Apache-2.0
#include "kvmodel.h"

#include <algorithm>
#include <cstdlib>
#include <unordered_map>

namespace kv {

DrawObserver* draw_observer = nullptr;

#ifdef KVGPU_PRECISION_STUDY
int precision_drop[kPrecisionPoints]; // low bits cut off at each point
#define KV_CUT(point, v) (((v) >> precision_drop[point]) << precision_drop[point])
#else
#define KV_CUT(point, v) (v)
#endif

namespace {

template<class T> T clamp(T v, T lo, T hi) { return v < lo ? lo : v > hi ? hi : v; }
// Arithmetic shift right by n, left when n is negative.
int64_t shift(int64_t v, int n) { return n >= 63 ? (v < 0 ? -1 : 0) : n >= 0 ? v >> n : v << -n; }

//-----------------------------------------------------------------------
// Mini floats of the mip level path: 12-bit significand, results cut off.
//-----------------------------------------------------------------------

Mini mini(bool neg, int e, uint64_t m)
{
	if(m == 0) return Mini{ false, 0, 0 };
	const int top = 63 - __builtin_clzll(m);
	return Mini{ neg, e + top - 11, static_cast<uint32_t>(top >= 11 ? m >> (top - 11) : m << (11 - top)) };
}
Mini mini_fp(f32 a) { return a == 0 ? Mini{ false, 0, 0 } : Mini{ fp_neg(a), fp_exp(a) - 150 + 12, fp_man(a) >> 12 }; }
Mini mini_mul(Mini a, Mini b) { return mini(a.neg != b.neg, a.e + b.e, static_cast<uint64_t>(a.m) * b.m); }
Mini mini_sub(Mini a, Mini b)
{
	b.neg = !b.neg;
	if(b.m == 0) return a;
	if(a.m == 0) return b;
	if(a.e < b.e || (a.e == b.e && a.m < b.m)) std::swap(a, b);
	const int d = a.e - b.e;
	const uint32_t x = a.m << 2, y = d > 13 ? 0 : (b.m << 2) >> d;
	return mini(a.neg, a.e - 2, a.neg == b.neg ? x + y : x - y);
}
Mini mini_add(Mini a, Mini b) { b.neg = !b.neg; return mini_sub(a, b); }
bool mini_less(Mini a, Mini b) { return b.m != 0 && (a.m == 0 || a.e < b.e || (a.e == b.e && a.m < b.m)); } // both >= 0

struct Log2Table
{
	int t[64];
	Log2Table() // round(64 log2(1 + (i + 1/2) / 64)), computed by repeated squaring
	{
		for(int i = 0; i < 64; ++i)
		{
			uint64_t x = static_cast<uint64_t>(129 + 2 * i) << 24; // 1.31
			int r = 0;
			for(int k = 0; k < 7; ++k)
			{
				x = (x * x) >> 31;
				r <<= 1;
				if(x >> 32) { x >>= 1; r |= 1; }
			}
			t[i] = (r + 1) >> 1;
		}
	}
};
int mini_log2(Mini a) // 1/64 units
{
	static const Log2Table table;
	return (a.e + 11) * 64 + table.t[(a.m >> 5) & 63];
}

//-----------------------------------------------------------------------
// Attribute scaling
//-----------------------------------------------------------------------

int32_t aligned(f32 a, int e) // significand of a on the scale 2^(e - 23)
{
	if(a == 0) return 0;
	const int right = e + 127 - fp_exp(a);
	const int32_t m = right > 24 ? 0 : static_cast<int32_t>(fp_man(a) >> right);
	return fp_neg(a) ? -m : m;
}

} // namespace

//-----------------------------------------------------------------------
// Vertices
//-----------------------------------------------------------------------

Vertex transform_vertex(const State& state, const f32 in[18])
{
	const uint32_t* w = state.w;
	const bool sky = KV_FIELD(w[KVGPU_ST_SHADE], KVGPU_SHADE_MODE) == KVGPU_MODE_SKY;
	f32 data[18];
	for(int i = 0; i < 18; ++i) data[i] = fp_read(in[i]);
	const f32* position = data;
	const f32 texcoord[4] = { data[11], data[12], data[13], kFpOne };
	const f32 normal[4] = { data[4], data[5], data[6], 0 };

	Vertex v;
	for(int i = 0; i < 4; ++i) v.clip[i] = fp_dot4(&w[KVGPU_ST_MATRIX_CLIP + 4 * i], position);
	for(int i = 0; i < 2; ++i) v.a[kU + i] = fp_dot4(&w[KVGPU_ST_MATRIX_UV + 4 * i], texcoord);
	for(int i = 0; i < 3; ++i) v.a[kQx + i] = fp_dot4(&w[KVGPU_ST_MATRIX_LIGHT + 4 * i], sky ? texcoord : position);
	f32 n[4];
	for(int i = 0; i < 3; ++i)
	{
		const f32 row[4] = { w[KVGPU_ST_MATRIX_NORMAL + 3 * i], w[KVGPU_ST_MATRIX_NORMAL + 3 * i + 1], w[KVGPU_ST_MATRIX_NORMAL + 3 * i + 2], 0 };
		n[i] = fp_dot4(row, normal);
	}
	n[3] = 0;
	const f32 scale = fp_rsqrt(fp_dot4(n, n));
	for(int i = 0; i < 3; ++i) v.a[kNx + i] = fp_mul(n[i], scale);
	for(int i = 0; i < 4; ++i) v.a[kR + i] = data[7 + i];
	v.a[kFog] = fp_dot4(&w[KVGPU_ST_FOG_ROW], position);
	return v;
}

//-----------------------------------------------------------------------
// Clipping
//-----------------------------------------------------------------------

namespace {

// Distance to a clip plane, inside when not negative: near, far, then the
// guard band at twice the screen.
f32 plane_distance(const Vertex& v, int plane)
{
	const f32 w2 = fp_scale2(v.clip[3], 1);
	switch(plane)
	{
	case 0: return fp_add(v.clip[3], v.clip[2]);
	case 1: return fp_sub(v.clip[3], v.clip[2]);
	case 2: return fp_add(w2, v.clip[0]);
	case 3: return fp_sub(w2, v.clip[0]);
	case 4: return fp_add(w2, v.clip[1]);
	default: return fp_sub(w2, v.clip[1]);
	}
}

Vertex between(const Vertex& in, f32 din, const Vertex& out, f32 dout)
{
	const f32 t = fp_mul(din, fp_rcp(fp_sub(din, dout)));
	Vertex v;
	for(int i = 0; i < 4; ++i) v.clip[i] = fp_add(in.clip[i], fp_mul(t, fp_sub(out.clip[i], in.clip[i])));
	for(int i = 0; i < kAttributes; ++i) v.a[i] = fp_add(in.a[i], fp_mul(t, fp_sub(out.a[i], in.a[i])));
	return v;
}

} // namespace

std::vector<Vertex> clip_triangle(const Vertex& a, const Vertex& b, const Vertex& c)
{
	std::vector<Vertex> polygon;
	const Vertex* corner[3] = { &a, &b, &c };
	// Outside the same side of the screen: nothing to draw.
	for(int axis = 0; axis < 3; ++axis)
	{
		int below = 0, above = 0;
		for(int i = 0; i < 3; ++i)
		{
			const f32 x = corner[i]->clip[axis], w = corner[i]->clip[3];
			below += fp_less(x, fp_negate(w)) ? 1 : 0;
			above += fp_less(w, x) ? 1 : 0;
		}
		if(below == 3 || above == 3) return polygon;
	}
	polygon.assign({ a, b, c });
	for(int plane = 0; plane < 6 && !polygon.empty(); ++plane)
	{
		std::vector<Vertex> next;
		for(size_t i = 0; i < polygon.size(); ++i)
		{
			const Vertex& p = polygon[i];
			const Vertex& q = polygon[(i + 1) % polygon.size()];
			const f32 dp = plane_distance(p, plane), dq = plane_distance(q, plane);
			if(!fp_neg(dp)) next.push_back(p);
			// Always from the inner to the outer corner, so that neighbours agree.
			if(fp_neg(dp) != fp_neg(dq)) next.push_back(fp_neg(dq) ? between(p, dp, q, dq) : between(q, dq, p, dp));
		}
		if(next.size() < 3) next.clear();
		polygon.swap(next);
	}
	return polygon;
}

ScreenVertex project(const State& state, const Vertex& v)
{
	ScreenVertex s;
	const uint32_t* w = state.w;
	s.iw = fp_abs(fp_rcp(v.clip[3]));
	const f32 x = fp_mul(v.clip[0], s.iw), y = fp_mul(v.clip[1], s.iw);
	s.x = static_cast<int32_t>(fp_to_fixed(fp_add(w[KVGPU_ST_VIEWPORT + 1], fp_mul(w[KVGPU_ST_VIEWPORT], x)), 8, 20));
	s.y = static_cast<int32_t>(fp_to_fixed(fp_add(w[KVGPU_ST_VIEWPORT + 3], fp_mul(w[KVGPU_ST_VIEWPORT + 2], y)), 8, 20));
	s.z = fp_add(fp_scale2(fp_mul(v.clip[2], s.iw), -1), kFpHalf);
	for(int i = 0; i < kAttributes; ++i) s.a[i] = v.a[i];
	return s;
}

//-----------------------------------------------------------------------
// Setup
//-----------------------------------------------------------------------

bool setup_triangle(const State& state, const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c, Triangle& t)
{
	const uint32_t* w = state.w;
	const ScreenVertex* v[3] = { &a, &b, &c };
	auto area2 = [&v]() {
		return static_cast<int64_t>(v[1]->x - v[0]->x) * (v[2]->y - v[0]->y) - static_cast<int64_t>(v[2]->x - v[0]->x) * (v[1]->y - v[0]->y);
	};
	int64_t area = area2();
	const uint32_t raster = w[KVGPU_ST_RASTER], cull = KV_FIELD(raster, KVGPU_RASTER_CULL);
	if(area == 0 || (area > 0 && cull == KVGPU_CULL_CW) || (area < 0 && cull == KVGPU_CULL_CCW)) return false;
	if(area < 0) { std::swap(v[1], v[2]); area = -area; }

	const Rect tile = state.tile(), clip = state.clip();
	const int x0 = std::min({ v[0]->x, v[1]->x, v[2]->x }), x1 = std::max({ v[0]->x, v[1]->x, v[2]->x });
	const int y0 = std::min({ v[0]->y, v[1]->y, v[2]->y }), y1 = std::max({ v[0]->y, v[1]->y, v[2]->y });
	// Pixels whose center (n + 1/2) lies inside the bounding box.
	t.box.x0 = std::max((x0 + 127) >> 8, clip.x0) - tile.x0;
	t.box.y0 = std::max((y0 + 127) >> 8, clip.y0) - tile.y0;
	t.box.x1 = std::min((x1 + 128) >> 8, clip.x1) - tile.x0;
	t.box.y1 = std::min((y1 + 128) >> 8, clip.y1) - tile.y0;
	if(t.box.x0 >= t.box.x1 || t.box.y0 >= t.box.y1) return false;

	int64_t dx[3], dy[3]; // edge i runs opposite corner i
	for(int i = 0; i < 3; ++i)
	{
		const ScreenVertex &from = *v[(i + 1) % 3], &to = *v[(i + 2) % 3];
		dx[i] = to.x - from.x;
		dy[i] = to.y - from.y;
		t.e[i] = dx[i] * (tile.y0 * 256 + 128 - from.y) - dy[i] * (tile.x0 * 256 + 128 - from.x);
		t.ex[i] = -dy[i] * 256;
		t.ey[i] = dx[i] * 256;
		t.bias[i] = dy[i] < 0 || (dy[i] == 0 && dx[i] > 0) ? 0 : -1; // left and top edges are inside
	}

	// Perspective: 1/w on a common scale with 23 fraction bits.
	const int top = std::max({ fp_exp(v[0]->iw), fp_exp(v[1]->iw), fp_exp(v[2]->iw) });
	int64_t q[3];
	for(int i = 0; i < 3; ++i) t.q[i] = static_cast<uint32_t>(q[i] = KV_CUT(kCutWeight, shift(static_cast<int64_t>(v[i]->iw ? fp_man(v[i]->iw) : 0), top - fp_exp(v[i]->iw))));
	t.n1 = static_cast<int128>(t.e[1]) * q[1]; t.n1x = static_cast<int128>(t.ex[1]) * q[1]; t.n1y = static_cast<int128>(t.ey[1]) * q[1];
	t.n2 = static_cast<int128>(t.e[2]) * q[2]; t.n2x = static_cast<int128>(t.ex[2]) * q[2]; t.n2y = static_cast<int128>(t.ey[2]) * q[2];
	t.s = static_cast<int128>(t.e[0]) * q[0] + t.n1 + t.n2;
	t.sx = static_cast<int128>(t.ex[0]) * q[0] + t.n1x + t.n2x;
	t.sy = static_cast<int128>(t.ey[0]) * q[0] + t.n1y + t.n2y;
	t.s_exp = top - 127 - 23;

	// Depth plane, slopes per pixel.
	const f32 inverse_area = fp_scale2(fp_rcp(fp_from_int(area)), 8);
	const f32 dz1 = fp_sub(v[1]->z, v[0]->z), dz2 = fp_sub(v[2]->z, v[0]->z);
	const f32 x10 = fp_from_int(v[1]->x - v[0]->x), y10 = fp_from_int(v[1]->y - v[0]->y);
	const f32 x20 = fp_from_int(v[2]->x - v[0]->x), y20 = fp_from_int(v[2]->y - v[0]->y);
	const f32 zx = fp_mul(fp_sub(fp_mul(dz1, y20), fp_mul(dz2, y10)), inverse_area);
	const f32 zy = fp_mul(fp_sub(fp_mul(dz2, x10), fp_mul(dz1, x20)), inverse_area);
	// At the center of screen pixel (0, 0), so that every tile sees the same plane.
	f32 z = fp_add(fp_add(v[0]->z, fp_mul(fp_scale2(zx, -8), fp_from_int(128 - v[0]->x))),
		fp_mul(fp_scale2(zy, -8), fp_from_int(128 - v[0]->y)));
	if(KV_FIELD(raster, KVGPU_RASTER_OFFSET))
	{
		const f32 slope = fp_less(fp_abs(zx), fp_abs(zy)) ? fp_abs(zy) : fp_abs(zx);
		z = fp_add(z, fp_add(w[KVGPU_ST_OFFSET_UNITS], fp_mul(w[KVGPU_ST_OFFSET_SLOPE], slope)));
	}
	t.zx = fp_to_fixed(zx, 40, 56);
	t.zy = fp_to_fixed(zy, 40, 56);
	t.z = fp_to_fixed(z, 40, 56) + t.zx * tile.x0 + t.zy * tile.y0; // modulo 2^56

	// Attributes: differences to corner 0 on one scale each; the normal and
	// the cube direction share one scale, because only their direction counts.
	const bool sky = KV_FIELD(w[KVGPU_ST_SHADE], KVGPU_SHADE_MODE) == KVGPU_MODE_SKY;
	f32 d1[kAttributes], d2[kAttributes];
	int scale[kAttributes];
	for(int i = 0; i < kAttributes; ++i)
	{
		d1[i] = fp_sub(v[1]->a[i], v[0]->a[i]);
		d2[i] = fp_sub(v[2]->a[i], v[0]->a[i]);
		scale[i] = std::max({ fp_exp(v[0]->a[i]), fp_exp(d1[i]), fp_exp(d2[i]) }) - 127;
	}
	scale[kNx] = scale[kNy] = scale[kNz] = std::max({ scale[kNx], scale[kNy], scale[kNz] });
	if(sky) scale[kQx] = scale[kQy] = scale[kQz] = std::max({ scale[kQx], scale[kQy], scale[kQz] });
	for(int i = 0; i < kAttributes; ++i)
		t.a[i] = Attribute{ aligned(v[0]->a[i], scale[i]), aligned(d1[i], scale[i]), aligned(d2[i], scale[i]), scale[i] };

	// Slopes of u/w, v/w (in texels of texture 0) and 1/w per pixel.
	const f32 width = fp_from_int(KV_FIELD(w[KVGPU_ST_TEX0_SIZE], KVGPU_TEX0_SIZE_W) + 1);
	const f32 height = fp_from_int(KV_FIELD(w[KVGPU_ST_TEX0_SIZE], KVGPU_TEX0_SIZE_H) + 1);
	f32 gx[3], gy[3];
	for(int i = 0; i < 3; ++i)
	{
		gx[i] = fp_mul(fp_from_int(t.ex[i]), v[i]->iw);
		gy[i] = fp_mul(fp_from_int(t.ey[i]), v[i]->iw);
	}
	const f32 u1 = fp_mul(d1[kU], width), u2 = fp_mul(d2[kU], width), v1 = fp_mul(d1[kV], height), v2 = fp_mul(d2[kV], height);
	t.gux = mini_fp(fp_add(fp_mul(gx[1], u1), fp_mul(gx[2], u2)));
	t.guy = mini_fp(fp_add(fp_mul(gy[1], u1), fp_mul(gy[2], u2)));
	t.gvx = mini_fp(fp_add(fp_mul(gx[1], v1), fp_mul(gx[2], v2)));
	t.gvy = mini_fp(fp_add(fp_mul(gy[1], v1), fp_mul(gy[2], v2)));
	t.gsx = mini_fp(fp_add(fp_add(gx[1], gx[2]), gx[0]));
	t.gsy = mini_fp(fp_add(fp_add(gy[1], gy[2]), gy[0]));
	return true;
}

//-----------------------------------------------------------------------
// Rasteriser and interpolation
//-----------------------------------------------------------------------

void rasterize(const Triangle& t, std::vector<Pixel>& out)
{
	for(int y = t.box.y0; y < t.box.y1; ++y)
		for(int x = t.box.x0; x < t.box.x1; ++x)
		{
			bool inside = true;
			for(int i = 0; i < 3; ++i) inside = inside && t.e[i] + t.ex[i] * x + t.ey[i] * y + t.bias[i] >= 0;
			if(!inside) continue;
			// 56-bit wrap around, then 24 of the 40 fraction bits.
			const int64_t z = static_cast<int64_t>(static_cast<uint64_t>(t.z + t.zx * x + t.zy * y) << 8) >> 24;
			out.push_back(Pixel{ x, y, static_cast<uint32_t>(clamp<int64_t>(z, 0, 0xffffff)),
				t.n1 + t.n1x * x + t.n1y * y, t.n2 + t.n2x * x + t.n2y * y, t.s + t.sx * x + t.sy * y });
		}
}

namespace {

int top_bit(int128 v)
{
	const uint64_t hi = static_cast<uint64_t>(static_cast<unsigned __int128>(v) >> 64), lo = static_cast<uint64_t>(v);
	return hi ? 127 - __builtin_clzll(hi) : lo ? 63 - __builtin_clzll(lo) : 0;
}

} // namespace

Fragment interpolate(const State& state, const Triangle& t, const Pixel& p)
{
	Fragment f;
	const int top = top_bit(p.s);
	auto normalized = [top](int128 v) { return static_cast<uint32_t>(top >= 24 ? v >> (top - 24) : v << (24 - top)); };
	const uint32_t s = p.s == 0 ? 1u << 24 : normalized(p.s);
	const uint64_t r = recip(s);
	f.b1 = std::min<uint32_t>(static_cast<uint32_t>((normalized(p.n1) * r) >> 25), 1u << 24);
	f.b2 = std::min<uint32_t>(static_cast<uint32_t>((normalized(p.n2) * r) >> 25), 1u << 24);
	f.b1 = KV_CUT(kCutFine, f.b1);
	f.b2 = KV_CUT(kCutFine, f.b2);
	const int64_t c1 = KV_CUT(kCutCoarse, (f.b1 + 64) >> 7), c2 = KV_CUT(kCutCoarse, (f.b2 + 64) >> 7); // u0.17 for the less demanding attributes
	for(int i = 0; i < kAttributes; ++i)
	{
		const Attribute& a = t.a[i];
		if(i <= kQz) f.v[i] = static_cast<int32_t>(a.m0 + ((f.b1 * static_cast<int64_t>(a.m1) + f.b2 * static_cast<int64_t>(a.m2)) >> 24));
		else f.v[i] = static_cast<int32_t>(a.m0 + ((c1 * a.m1 + c2 * a.m2) >> 17));
	}

	// Mip level: d(u)/dx = (gux - (u - u0) gsx) / s, and so on.
	const int64_t du = f.v[kU] - t.a[kU].m0, dv = f.v[kV] - t.a[kV].m0;
	const uint32_t size = state.w[KVGPU_ST_TEX0_SIZE];
	const Mini mu = mini_mul(mini(du < 0, t.a[kU].e - 23, std::llabs(du)), mini(false, 0, KV_FIELD(size, KVGPU_TEX0_SIZE_W) + 1));
	const Mini mv = mini_mul(mini(dv < 0, t.a[kV].e - 23, std::llabs(dv)), mini(false, 0, KV_FIELD(size, KVGPU_TEX0_SIZE_H) + 1));
	const Mini ux = mini_sub(t.gux, mini_mul(mu, t.gsx)), vx = mini_sub(t.gvx, mini_mul(mv, t.gsx));
	const Mini uy = mini_sub(t.guy, mini_mul(mu, t.gsy)), vy = mini_sub(t.gvy, mini_mul(mv, t.gsy));
	const Mini rx = mini_add(mini_mul(ux, ux), mini_mul(vx, vx)), ry = mini_add(mini_mul(uy, uy), mini_mul(vy, vy));
	const Mini rho = mini_less(rx, ry) ? ry : rx;
	f.lod = rho.m == 0 ? -4096 : (mini_log2(rho) >> 1) - mini_log2(Mini{ false, top - 11 + t.s_exp, s >> 13 });
	return f;
}

//-----------------------------------------------------------------------
// Textures
//-----------------------------------------------------------------------

uint32_t texture_coordinate(int32_t value, int e, bool clamp_edge)
{
	const int64_t v = shift(static_cast<int64_t>(value), clamp(-e - 1, -36, 40)); // 24 fraction bits
	if(!clamp_edge) return static_cast<uint32_t>(v) & 0xffffffu;
	return static_cast<uint32_t>(clamp<int64_t>(v, 0, 1 << 24));
}

TexFootprint texture_footprint(const State& state, const TexRequest& r)
{
	const uint32_t size = state.w[r.unit ? KVGPU_ST_TEX1_SIZE : KVGPU_ST_TEX0_SIZE];
	const uint32_t mode = state.w[r.unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE];
	const int levels = KV_FIELD(size, KVGPU_TEX0_SIZE_LEVELS);
	const int bias = static_cast<int>(KV_FIELD(mode, KVGPU_TEX0_MODE_LOD_BIAS) ^ 32) - 32;
	TexFootprint f;
	f.level = clamp((r.lod + bias * 8 + 32) >> 6, 0, levels);
	const uint32_t coordinate[2] = { r.u, r.v };
	const int full[2] = { static_cast<int>(KV_FIELD(size, KVGPU_TEX0_SIZE_W)) + 1, static_cast<int>(KV_FIELD(size, KVGPU_TEX0_SIZE_H)) + 1 };
	for(int axis = 0; axis < 2; ++axis)
	{
		const int n = std::max(1, full[axis] >> f.level);
		const bool clamp_edge = (mode >> (KVGPU_TEX0_MODE_CLAMP_U_SHIFT + axis)) & 1;
		const int position = static_cast<int>((static_cast<uint64_t>(coordinate[axis]) * n) >> 16); // texels, 8 fraction bits
		int* i = axis ? f.y : f.x;
		int& weight = axis ? f.wv : f.wu;
		if(KV_FIELD(mode, KVGPU_TEX0_MODE_NEAREST))
		{
			i[0] = i[1] = std::min(position >> 8, n - 1);
			weight = 0;
			continue;
		}
		const int left = (position - 128) >> 8;
		weight = (position - 128) & 255;
		if(clamp_edge) { i[0] = clamp(left, 0, n - 1); i[1] = clamp(left + 1, 0, n - 1); }
		else { i[0] = left < 0 ? n - 1 : left; i[1] = left + 1 >= n ? 0 : left + 1; }
	}
	return f;
}

uint64_t texture_block_address(const State& state, int unit, int face, int level, int bx, int by)
{
	const uint32_t* w = state.w;
	const uint32_t size = w[unit ? KVGPU_ST_TEX1_SIZE : KVGPU_ST_TEX0_SIZE], mode = w[unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE];
	const uint32_t format = KV_FIELD(mode, KVGPU_TEX0_MODE_FORMAT);
	const int blocks = (std::max(1, static_cast<int>(KV_FIELD(size, KVGPU_TEX0_SIZE_W) + 1) >> level) + 3) >> 2;
	const uint64_t offset = (w[(unit ? KVGPU_ST_TEX1_LEVEL : KVGPU_ST_TEX0_LEVEL) + level] & 0xffffffu) +
		(face ? static_cast<uint64_t>(w[KVGPU_ST_TEX0_FACE] & 0xffffffu) * face : 0);
	const int bytes_log2 = format == KVGPU_FORMAT_RGBA8 ? 6 : format == KVGPU_FORMAT_BC1 ? 3 : 4;
	return ((static_cast<uint64_t>(w[unit ? KVGPU_ST_TEX1_BASE : KVGPU_ST_TEX0_BASE]) + offset) << 6) +
		(static_cast<uint64_t>(by * blocks + bx) << bytes_log2);
}

void decode_block(int format, const uint8_t* bytes, uint8_t rgba[16][4])
{
	if(format == KVGPU_FORMAT_RGBA8)
	{
		for(int i = 0; i < 64; ++i) rgba[i / 4][i % 4] = bytes[i];
		return;
	}
	const uint8_t* c = format == KVGPU_FORMAT_BC1 ? bytes : bytes + 8;
	const uint32_t c0 = c[0] | (c[1] << 8), c1 = c[2] | (c[3] << 8);
	uint32_t palette[4][4];
	for(int i = 0; i < 2; ++i)
	{
		const uint32_t v = i ? c1 : c0, r = v >> 11, g = (v >> 5) & 63, b = v & 31;
		palette[i][0] = (r << 3) | (r >> 2);
		palette[i][1] = (g << 2) | (g >> 4);
		palette[i][2] = (b << 3) | (b >> 2);
	}
	for(int i = 0; i < 4; ++i) palette[i][3] = 255;
	for(int k = 0; k < 3; ++k)
	{
		const uint32_t a = palette[0][k], b = palette[1][k];
		if(format != KVGPU_FORMAT_BC1 || c0 > c1) { palette[2][k] = (2 * a + b + 1) / 3; palette[3][k] = (a + 2 * b + 1) / 3; }
		else { palette[2][k] = (a + b + 1) / 2; palette[3][k] = 0; palette[3][3] = 0; }
	}
	uint32_t alpha[8];
	uint64_t alpha_bits = 0;
	if(format == KVGPU_FORMAT_BC3)
	{
		const uint32_t a0 = alpha[0] = bytes[0], a1 = alpha[1] = bytes[1];
		for(uint32_t k = 1; k < 7; ++k)
			alpha[k + 1] = a0 > a1 ? ((7 - k) * a0 + k * a1 + 3) / 7 : k < 5 ? ((5 - k) * a0 + k * a1 + 2) / 5 : k == 5 ? 0 : 255;
		for(int i = 0; i < 6; ++i) alpha_bits |= static_cast<uint64_t>(bytes[2 + i]) << (8 * i);
	}
	for(int i = 0; i < 16; ++i)
	{
		const uint32_t* p = palette[(c[4 + i / 4] >> (2 * (i % 4))) & 3];
		for(int k = 0; k < 4; ++k) rgba[i][k] = static_cast<uint8_t>(p[k]);
		if(format == KVGPU_FORMAT_BC2) rgba[i][3] = static_cast<uint8_t>(((bytes[i / 2] >> (4 * (i % 2))) & 15) * 17);
		if(format == KVGPU_FORMAT_BC3) rgba[i][3] = static_cast<uint8_t>(alpha[(alpha_bits >> (3 * i)) & 7]);
	}
}

Texel filter_texels(const uint8_t t00[4], const uint8_t t10[4], const uint8_t t01[4], const uint8_t t11[4], int wu, int wv)
{
	Texel r;
	for(int k = 0; k < 4; ++k)
	{
		const int upper = t00[k] * (256 - wu) + t10[k] * wu, lower = t01[k] * (256 - wu) + t11[k] * wu;
		const int c = (upper * (256 - wv) + lower * wv + 128) >> 8; // 255 is 255 * 256
		r.c[k] = (c * 257 + 2048) >> 12;                            // 255 is 4096
	}
	return r;
}

//-----------------------------------------------------------------------
// Fragment equations
//-----------------------------------------------------------------------

namespace {

// v = x * 2^(2 k + 16) with x in [1, 4) as 16.16; returns 2^17 / sqrt(x)
int inverse_root(int64_t v, int& k)
{
	if(v <= 0) { k = 0; return 0; }
	const int top = 63 - __builtin_clzll(static_cast<uint64_t>(v));
	k = (top >> 1) - 8;
	return static_cast<int>(rsqrt(static_cast<uint32_t>(shift(v, 2 * k))));
}

// Attribute i with the given number of fraction bits.
int64_t scaled(const Triangle& t, const Fragment& f, int i, int frac)
{
	return shift(static_cast<int64_t>(f.v[i]), clamp(23 - frac - t.a[i].e, -36, 40));
}

} // namespace

int lut_lookup(const uint32_t* table, uint32_t coordinate)
{
	const uint32_t entry = table[(coordinate >> 8) & 255];
	const int value = static_cast<int>(entry & 0xffffu), step = static_cast<int16_t>(entry >> 16);
	return value + ((step * static_cast<int>(coordinate & 255)) >> 8);
}

int light_amount(const State& state, const Triangle& t, const Fragment& f)
{
	const uint32_t* w = state.w;
	const uint32_t options = w[KVGPU_ST_SHADE];
	int64_t q[3], n[3];
	for(int i = 0; i < 3; ++i)
	{
		q[i] = KV_CUT(kCutLight, clamp<int64_t>(scaled(t, f, kQx + i, 16), -131072, 131071)); // s1.16
		n[i] = KV_CUT(kCutLight, f.v[kNx + i] >> 8);                                        // 18 bits, common scale
	}
	const int64_t distance2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2]; // 32 fraction bits
	const int64_t radial = distance2 >> 16;
	if(radial >= 65536) return 0;
	const int64_t normal2 = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
	const int64_t facing = -(n[0] * q[0] + n[1] * q[1] + n[2] * q[2]);
	if(facing <= 0) return 0;
	int kd, kn;
	const int rd = inverse_root(distance2, kd), rn = inverse_root(normal2, kn);
	// facing / (|q| |n|) with 24 fraction bits, then 16.
	const int64_t cosine = (((shift(facing, kd + kn - 8) * rd) >> 17) * rn) >> 17;
	const int64_t diffuse = std::min<int64_t>(cosine >> 8, 65536);
	int64_t attenuation = lut_lookup(&state.lut[KVGPU_LUT_RADIAL][KV_FIELD(options, KVGPU_SHADE_RADIAL_BANK) * 256], static_cast<uint32_t>(radial));
	if(KV_FIELD(options, KVGPU_SHADE_SPOT))
	{
		int64_t along = 0;
		for(int i = 0; i < 3; ++i) along -= q[i] * (static_cast<int32_t>(w[KVGPU_ST_SPOT_AXIS + i] << 14) >> 14);
		const int64_t angle = (shift(along, kd + 8) * rd) >> 17; // cosine, 16 fraction bits
		const int64_t inside = angle - (static_cast<int32_t>(w[KVGPU_ST_SPOT_COS] << 14) >> 14);
		if(inside <= 0) return 0;
		const int64_t cone = std::min<int64_t>((inside * (w[KVGPU_ST_SPOT_SCALE] & 0xffffffu)) >> 10, 65536);
		if(cone == 0) return 0;
		attenuation = (attenuation * lut_lookup(&state.lut[KVGPU_LUT_SPOT][KV_FIELD(options, KVGPU_SHADE_SPOT_BANK) * 256],
			static_cast<uint32_t>(65536 - cone))) >> 16;
	}
	return static_cast<int>((diffuse * attenuation) >> 16);
}

void cube_coordinates(const Triangle& t, const Fragment& f, int& face, uint32_t& u, uint32_t& v)
{
	(void)t;
	int64_t d[3], m[3];
	for(int i = 0; i < 3; ++i) { d[i] = f.v[kQx + i] >> 8; m[i] = std::llabs(d[i]); }
	const int axis = m[0] >= m[1] && m[0] >= m[2] ? 0 : m[1] >= m[2] ? 1 : 2;
	const bool neg = d[axis] < 0;
	face = 2 * axis + (neg ? 1 : 0);
	const int64_t s = axis == 0 ? (neg ? d[2] : -d[2]) : axis == 1 ? d[0] : (neg ? -d[0] : d[0]);
	const int64_t tc = axis == 1 ? (neg ? -d[2] : d[2]) : -d[1];
	int k;
	const int r = inverse_root(m[axis] * m[axis], k);
	// 1/2 + s / (2 major) with 24 fraction bits.
	auto unit = [r, k](int64_t c) {
		return static_cast<uint32_t>(clamp<int64_t>((1 << 23) + (shift(c << 16, k + 8) * r >> 10), 0, 1 << 24));
	};
	u = unit(s);
	v = unit(tc);
}

bool dither_kills(const State& state, int x, int y)
{
	const uint32_t phase = (12664746u * static_cast<uint32_t>(x) + 9560334u * static_cast<uint32_t>(y) + 11112540u) & 0xffffffu;
	return phase > (state.w[KVGPU_ST_COVERAGE] & 0xffffffu);
}

bool shade(const State& state, const Triangle& t, const Fragment& f, const Texel& t0, const Texel& t1, uint32_t& rgba)
{
	const uint32_t* w = state.w;
	const uint32_t options = w[KVGPU_ST_SHADE], mode = KV_FIELD(options, KVGPU_SHADE_MODE);
	if(KV_FIELD(options, KVGPU_SHADE_KILL_TEX0) && t0.c[3] < 2048) return false;
	if(KV_FIELD(options, KVGPU_SHADE_KILL_TEX1) && t1.c[3] < 2048) return false;

	int c[4]; // u3.12
	for(int i = 0; i < 4; ++i)
	{
		const int constant = static_cast<int>((w[KVGPU_ST_COLOR + i / 2] >> (16 * (i % 2))) & 0x7fffu);
		const int factor = KV_FIELD(options, KVGPU_SHADE_VERTEX_COLOR) ? static_cast<int>(clamp<int64_t>(scaled(t, f, kR + i, 12), 0, 32767)) : constant;
		c[i] = KV_CUT(kCutColor, std::min((KV_CUT(kCutColor, t0.c[i]) * KV_CUT(kCutColor, factor) + 2048) >> 12, 32767));
	}
	if(KV_FIELD(options, KVGPU_SHADE_KILL_ALPHA) && c[3] < 41) return false;

	int fog = 0; // u0.16
	if(KV_FIELD(options, KVGPU_SHADE_FOG))
		fog = lut_lookup(&state.lut[KVGPU_LUT_FOG][KV_FIELD(options, KVGPU_SHADE_FOG_BANK) * 256],
			static_cast<uint32_t>(clamp<int64_t>(scaled(t, f, kFog, 16), 0, 65535)));
	auto gamma = [&state, options](int v) {
		v = std::min(v, 4096);
		if(!KV_FIELD(options, KVGPU_SHADE_GAMMA)) return v;
		return (lut_lookup(&state.lut[KVGPU_LUT_GAMMA][0], static_cast<uint32_t>(std::min(v, 4095)) << 4) + 8) >> 4;
	};

	if(mode == KVGPU_MODE_LIT)
	{
		const int64_t light = KV_FIELD(options, KVGPU_SHADE_LIGHT) ? light_amount(state, t, f) : 0;
		for(int i = 0; i < 3; ++i)
		{
			const int at = i / 2, half = 16 * (i % 2);
			const int64_t ambient = (w[KVGPU_ST_AMBIENT + at] >> half) & 0xffffu, color = (w[KVGPU_ST_LIGHT + at] >> half) & 0xffffu;
			const int64_t arriving = std::min<int64_t>(ambient + ((color * light) >> 16), 65535);
			int64_t v = std::min<int64_t>((c[i] * arriving + 2048) >> 12, 65535);
			if(KV_FIELD(options, KVGPU_SHADE_EMISSION))
				v = std::min<int64_t>(v + ((t1.c[i] * static_cast<int64_t>(w[KVGPU_ST_EMISSION] & 0xffffu) + 2048) >> 12), 65535);
			const int64_t toward = (w[KVGPU_ST_FOG_COLOR + at] >> half) & 0x1fffu;
			v += ((toward - v) * fog + 32768) >> 16;
			c[i] = gamma(static_cast<int>(KV_CUT(kCutColor, v)));
		}
	}
	else if(mode == KVGPU_MODE_BLEND)
	{
		const int64_t opacity = std::min<int64_t>(w[KVGPU_ST_OPACITY] & 0x1fffu, 4096);
		const int a = static_cast<int>((opacity * (65536 - fog) + 32768) >> 16); // u1.12
		const uint32_t mix = KV_FIELD(options, KVGPU_SHADE_MIX);
		const int rest = mix == KVGPU_MIX_TO_ONE ? 4096 - a : mix == KVGPU_MIX_TO_HALF ? (4096 - a) >> 1 : 0;
		for(int i = 0; i < 3; ++i)
		{
			c[i] = gamma(c[i]);
			if(mix != KVGPU_MIX_ALPHA_ONLY) c[i] = ((c[i] * a + 2048) >> 12) + rest;
		}
		if(mix >= KVGPU_MIX_ALPHA_ONLY) c[3] = (c[3] * a + 2048) >> 12;
	}
	else
		for(int i = 0; i < 3; ++i) c[i] = gamma(c[i]);

	if(KV_FIELD(options, KVGPU_SHADE_OPAQUE)) c[3] = 4096;
	rgba = 0;
	for(int i = 0; i < 4; ++i) rgba |= static_cast<uint32_t>((std::min(c[i], 4096) * 255 + 2048) >> 12) << (8 * i);
	return true;
}

//-----------------------------------------------------------------------
// Tests and blending
//-----------------------------------------------------------------------

bool depth_passes(int compare, uint32_t z, uint32_t stored)
{
	return ((compare & 1) && z < stored) || ((compare & 2) && z == stored) || ((compare & 4) && z > stored);
}

uint32_t blend(int mode, uint32_t source, uint32_t destination)
{
	uint32_t r = 0;
	const uint32_t alpha = source >> 24;
	for(int i = 0; i < 4; ++i)
	{
		const uint32_t s = (source >> (8 * i)) & 255, d = (destination >> (8 * i)) & 255;
		uint32_t v; // in 1/255
		switch(mode)
		{
		case KVGPU_BLEND_ADD: v = (s + d) * 255; break;
		case KVGPU_BLEND_MUL: v = s * d; break;
		case KVGPU_BLEND_MULX2: v = 2 * s * d; break;
		case KVGPU_BLEND_ALPHA: v = s * alpha + d * (255 - alpha); break;
		case KVGPU_BLEND_PREMUL: v = s * 255 + d * (255 - alpha); break;
		default: v = s * 255; break;
		}
		v = std::min(v, 65025u) + 128;
		r |= ((v + (v >> 8)) >> 8) << (8 * i); // round(v / 255)
	}
	return r;
}

//-----------------------------------------------------------------------
// The whole pipeline
//-----------------------------------------------------------------------

namespace {

class KvGpu : public Gpu
{
public:
	explicit KvGpu(Memory& memory) : Gpu(memory) {}

private:
	struct Block { uint8_t rgba[16][4]; };
	std::unordered_map<uint64_t, Block> blocks; // by address and format

	void invalidate() override { blocks.clear(); }

	const uint8_t* texel(int unit, int face, int level, int x, int y)
	{
		const uint32_t format = KV_FIELD(state.w[unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE], KVGPU_TEX0_MODE_FORMAT);
		const uint64_t addr = texture_block_address(state, unit, face, level, x >> 2, y >> 2);
		auto found = blocks.find((addr << 2) | format);
		if(found == blocks.end())
		{
			uint8_t bytes[64];
			if(!memory.read(addr, bytes, format == KVGPU_FORMAT_RGBA8 ? 64 : format == KVGPU_FORMAT_BC1 ? 8 : 16))
			{
				fail(KVGPU_ERR_BUS, static_cast<uint32_t>(addr >> 6));
				memset(bytes, 0, sizeof(bytes));
			}
			found = blocks.emplace((addr << 2) | format, Block()).first;
			decode_block(static_cast<int>(format), bytes, found->second.rgba);
		}
		return found->second.rgba[(y & 3) * 4 + (x & 3)];
	}

	Texel sample(const TexRequest& r)
	{
		++counters.texels;
		const TexFootprint f = texture_footprint(state, r);
		uint8_t t[4][4];
		for(int i = 0; i < 4; ++i) memcpy(t[i], texel(r.unit, r.face, f.level, f.x[i & 1], f.y[i >> 1]), 4);
		return filter_texels(t[0], t[1], t[2], t[3], f.wu, f.wv);
	}

	void draw_pixel(const Triangle& t, const Pixel& p)
	{
		const uint32_t raster = state.w[KVGPU_ST_RASTER], options = state.w[KVGPU_ST_SHADE];
		const bool test = KV_FIELD(raster, KVGPU_RASTER_DEPTH_TEST) != 0;
		uint32_t& stored = depth_at(p.x, p.y);
		++counters.fragments;
		const bool visible = !test || depth_passes(KV_FIELD(raster, KVGPU_RASTER_COMPARE), p.z, stored);
		// A fragment that its shader may drop is tested after shading, so its
		// textures are read even when it is hidden.
		if(!visible && !(options & ((1u << KVGPU_SHADE_KILL_TEX0_SHIFT) | (1u << KVGPU_SHADE_KILL_TEX1_SHIFT) | (1u << KVGPU_SHADE_KILL_ALPHA_SHIFT)))) return;
		const Rect tile = state.tile();
		if(KV_FIELD(options, KVGPU_SHADE_DITHER) && dither_kills(state, tile.x0 + p.x, tile.y0 + p.y)) return;
		++counters.shaded;
		const Fragment f = interpolate(state, t, p);
		Texel texels[2] = { { { 4096, 4096, 4096, 4096 } }, { { 4096, 4096, 4096, 4096 } } };
		for(int unit = 0; unit < 2; ++unit)
		{
			if(!((options >> (KVGPU_SHADE_TEX0_SHIFT + unit)) & 1)) continue;
			const uint32_t mode = state.w[unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE];
			TexRequest r = { unit, 0, texture_coordinate(f.v[kU], t.a[kU].e, KV_FIELD(mode, KVGPU_TEX0_MODE_CLAMP_U) != 0),
				texture_coordinate(f.v[kV], t.a[kV].e, KV_FIELD(mode, KVGPU_TEX0_MODE_CLAMP_V) != 0), f.lod };
			if(unit == 0 && KV_FIELD(mode, KVGPU_TEX0_MODE_CUBE)) { cube_coordinates(t, f, r.face, r.u, r.v); r.lod = -4096; }
			texels[unit] = sample(r);
		}
		uint32_t rgba;
		if(!shade(state, t, f, texels[0], texels[1], rgba) || !visible) return;
		uint32_t& cell = color_at(p.x, p.y);
		const uint32_t blended = blend(KV_FIELD(raster, KVGPU_RASTER_BLEND), rgba, cell);
		uint32_t mask = 0;
		for(int i = 0; i < 4; ++i) if((raster >> (KVGPU_RASTER_COLOR_MASK_SHIFT + i)) & 1) mask |= 255u << (8 * i);
		cell = (cell & ~mask) | (blended & mask);
		if(test && KV_FIELD(raster, KVGPU_RASTER_DEPTH_WRITE)) stored = p.z;
		++counters.written;
	}

	void draw(uint32_t count) override
	{
		const uint32_t vertex_count = state.w[KVGPU_ST_VERTEX_COUNT];
		std::vector<uint16_t> indices(count);
		if(count && !memory.read(state.address(KVGPU_ST_INDEX_BASE), &indices[0], count * 2u))
		{ fail(KVGPU_ERR_BUS, state.w[KVGPU_ST_INDEX_BASE]); return; }
		std::unordered_map<uint16_t, Vertex> cache;
		// The hardware keeps only the last 32. The result is the same, but the
		// counter has to show how often it transforms a vertex again.
		std::unordered_map<uint16_t, uint32_t> entered;
		uint32_t misses = 0;
		if(draw_observer) draw_observer->begin(*this, memory);
		std::vector<Pixel> pixels;
		for(uint32_t i = 0; i < count && error() == 0; i += 3)
		{
			const Vertex* v[3];
			for(int k = 0; k < 3; ++k)
			{
				const uint16_t index = indices[i + k];
				if(index >= vertex_count) { fail(KVGPU_ERR_INDEX, index); return; }
				auto found = cache.find(index);
				if(found == cache.end())
				{
					f32 in[18];
					if(!memory.read(state.address(KVGPU_ST_VERTEX_BASE) + index * 72u, in, 72))
					{ fail(KVGPU_ERR_BUS, state.w[KVGPU_ST_VERTEX_BASE]); return; }
					found = cache.emplace(index, transform_vertex(state, in)).first;
				}
				v[k] = &found->second;
				uint32_t& number = entered[index];
				if(number == 0 || misses - number >= 32) { number = ++misses; ++counters.vertices; }
			}
			++counters.triangles_in;
			const std::vector<Vertex> polygon = clip_triangle(*v[0], *v[1], *v[2]);
			for(size_t k = 2; k < polygon.size(); ++k)
			{
				Triangle t;
				if(!setup_triangle(state, project(state, polygon[0]), project(state, polygon[k - 1]), project(state, polygon[k]), t)) continue;
				++counters.triangles_setup;
				if(draw_observer) draw_observer->triangle(t);
				pixels.clear();
				rasterize(t, pixels);
				for(const Pixel& p : pixels) draw_pixel(t, p);
			}
		}
		if(draw_observer) draw_observer->end(*this);
	}
};

} // namespace

std::unique_ptr<Gpu> make_kv_gpu(Memory& memory) { return std::unique_ptr<Gpu>(new KvGpu(memory)); }

} // namespace kv
