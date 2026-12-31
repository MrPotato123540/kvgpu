// SPDX-License-Identifier: Apache-2.0
// The mathematical reference: the equations of docs/SPEC.md in double, without
// the number formats of the hardware. Positions are still snapped to 1/256
// pixel and results still rounded to 8 bits, as in every GPU.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include "kvmodel.h"

namespace kv {

namespace {

struct RefVertex { double clip[4], a[kAttributes]; };
struct Rgba { double c[4]; };

double dot(const double* a, const double* b, int n) { double r = 0; for(int i = 0; i < n; ++i) r += a[i] * b[i]; return r; }
double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

class RefGpu : public Gpu
{
public:
	explicit RefGpu(Memory& memory) : Gpu(memory) {}

private:
	struct Block { uint8_t rgba[16][4]; };
	std::unordered_map<uint64_t, Block> blocks;
	void invalidate() override { blocks.clear(); }

	double real(int index) const { float f; memcpy(&f, &state.w[index], 4); return f; }
	double fixed(int index, int high, int bits, int frac) const
	{ return ((state.w[index] >> (high ? 16 : 0)) & ((1u << bits) - 1)) / std::ldexp(1.0, frac); }
	double fixed_signed(int index) const { return (static_cast<int32_t>(state.w[index] << 14) >> 14) / 65536.0; }
	uint32_t option(int shift, uint32_t mask) const { return (state.w[KVGPU_ST_SHADE] >> shift) & mask; }
#define KV_OPTION(name) option(KVGPU_SHADE_##name##_SHIFT, KVGPU_SHADE_##name##_MASK)

	double table(int which, uint32_t bank, double x) const
	{
		const double p = clamp01(x) * 256;
		const int i = std::min(static_cast<int>(p), 255);
		const uint32_t e = state.lut[which][bank * 256 + i];
		return ((e & 0xffff) + static_cast<int16_t>(e >> 16) * (p - i)) / 65535.0;
	}

	RefVertex transform(const float in[18]) const
	{
		const bool sky = KV_OPTION(MODE) == KVGPU_MODE_SKY;
		const double position[4] = { in[0], in[1], in[2], in[3] }, normal[3] = { in[4], in[5], in[6] };
		const double texcoord[4] = { in[11], in[12], in[13], 1 };
		auto row = [this](int index, const double* v, int n) { double r = 0; for(int i = 0; i < n; ++i) r += real(index + i) * v[i]; return r; };
		RefVertex v;
		for(int i = 0; i < 4; ++i) v.clip[i] = row(KVGPU_ST_MATRIX_CLIP + 4 * i, position, 4);
		for(int i = 0; i < 2; ++i) v.a[kU + i] = row(KVGPU_ST_MATRIX_UV + 4 * i, texcoord, 4);
		for(int i = 0; i < 3; ++i) v.a[kQx + i] = row(KVGPU_ST_MATRIX_LIGHT + 4 * i, sky ? texcoord : position, 4);
		for(int i = 0; i < 3; ++i) v.a[kNx + i] = row(KVGPU_ST_MATRIX_NORMAL + 3 * i, normal, 3);
		const double length = std::sqrt(dot(&v.a[kNx], &v.a[kNx], 3));
		for(int i = 0; i < 3; ++i) v.a[kNx + i] = length > 0 ? v.a[kNx + i] / length : 0;
		for(int i = 0; i < 4; ++i) v.a[kR + i] = in[7 + i];
		v.a[kFog] = row(KVGPU_ST_FOG_ROW, position, 4);
		return v;
	}

	static double distance(const RefVertex& v, int plane)
	{
		const double other = plane < 2 ? v.clip[2] : plane < 4 ? v.clip[0] : v.clip[1];
		const double w = plane < 2 ? v.clip[3] : 2 * v.clip[3];
		return plane & 1 ? w - other : w + other;
	}

	const uint8_t* texel(int unit, int face, int level, int x, int y)
	{
		const uint32_t format = KV_FIELD(state.w[unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE], KVGPU_TEX0_MODE_FORMAT);
		const uint64_t addr = texture_block_address(state, unit, face, level, x >> 2, y >> 2);
		auto found = blocks.find((addr << 2) | format);
		if(found == blocks.end())
		{
			uint8_t bytes[64];
			memset(bytes, 0, sizeof(bytes));
			if(!memory.read(addr, bytes, format == KVGPU_FORMAT_RGBA8 ? 64 : format == KVGPU_FORMAT_BC1 ? 8 : 16))
				fail(KVGPU_ERR_BUS, static_cast<uint32_t>(addr >> 6));
			found = blocks.emplace((addr << 2) | format, Block()).first;
			decode_block(static_cast<int>(format), bytes, found->second.rgba);
		}
		return found->second.rgba[(y & 3) * 4 + (x & 3)];
	}

	Rgba sample(int unit, int face, double u, double v, double lod)
	{
		++counters.texels;
		const uint32_t size = state.w[unit ? KVGPU_ST_TEX1_SIZE : KVGPU_ST_TEX0_SIZE], mode = state.w[unit ? KVGPU_ST_TEX1_MODE : KVGPU_ST_TEX0_MODE];
		const int bias = static_cast<int>(KV_FIELD(mode, KVGPU_TEX0_MODE_LOD_BIAS) ^ 32) - 32;
		const int levels = KV_FIELD(size, KVGPU_TEX0_SIZE_LEVELS);
		const double wanted = std::floor(lod + bias / 8.0 + 0.5);
		const int level = wanted <= 0 ? 0 : wanted >= levels ? levels : static_cast<int>(wanted);
		const int full[2] = { static_cast<int>(KV_FIELD(size, KVGPU_TEX0_SIZE_W)) + 1, static_cast<int>(KV_FIELD(size, KVGPU_TEX0_SIZE_H)) + 1 };
		double coordinate[2] = { u, v }, weight[2];
		int at[2][2];
		for(int axis = 0; axis < 2; ++axis)
		{
			const int n = std::max(1, full[axis] >> level);
			const bool edge = (mode >> (KVGPU_TEX0_MODE_CLAMP_U_SHIFT + axis)) & 1;
			const double c = edge ? clamp01(coordinate[axis]) : coordinate[axis] - std::floor(coordinate[axis]);
			const bool nearest = KV_FIELD(mode, KVGPU_TEX0_MODE_NEAREST) != 0;
			const double p = nearest ? std::min(std::floor(c * n), n - 1.0) : c * n - 0.5;
			const int i = static_cast<int>(std::floor(p));
			weight[axis] = p - i;
			at[axis][0] = edge ? std::max(i, 0) : (i + n) % n;
			at[axis][1] = nearest ? at[axis][0] : edge ? std::min(i + 1, n - 1) : (i + 1) % n;
		}
		Rgba r = {};
		for(int k = 0; k < 4; ++k)
		{
			const double f = (k & 1 ? weight[0] : 1 - weight[0]) * (k >> 1 ? weight[1] : 1 - weight[1]);
			if(f == 0) continue;
			const uint8_t* t = texel(unit, face, level, at[0][k & 1], at[1][k >> 1]);
			for(int i = 0; i < 4; ++i) r.c[i] += f * t[i] / 255.0;
		}
		return r;
	}

	double light(const double* a) const
	{
		const double *q = &a[kQx], *n = &a[kNx];
		const double distance2 = dot(q, q, 3), normal2 = dot(n, n, 3);
		if(distance2 >= 1 || normal2 == 0) return 0;
		const double length = std::max(std::sqrt(distance2), 1e-9);
		const double facing = std::max(0.0, -dot(n, q, 3) / (length * std::sqrt(normal2)));
		double k = facing * table(KVGPU_LUT_RADIAL, KV_OPTION(RADIAL_BANK), distance2);
		if(KV_OPTION(SPOT))
		{
			double along = 0;
			for(int i = 0; i < 3; ++i) along -= q[i] * fixed_signed(KVGPU_ST_SPOT_AXIS + i);
			const double cone = clamp01((along / length - fixed_signed(KVGPU_ST_SPOT_COS)) * ((state.w[KVGPU_ST_SPOT_SCALE] & 0xffffff) / 1024.0));
			k *= cone > 0 ? table(KVGPU_LUT_SPOT, KV_OPTION(SPOT_BANK), 1 - cone) : 0;
		}
		return k;
	}

	double gamma(double v) const { v = clamp01(v); return KV_OPTION(GAMMA) ? table(KVGPU_LUT_GAMMA, 0, v) : v; }

	bool shade(const double* a, const Rgba& t0, const Rgba& t1, Rgba& out) const
	{
		if((KV_OPTION(KILL_TEX0) && t0.c[3] < 0.5) || (KV_OPTION(KILL_TEX1) && t1.c[3] < 0.5)) return false;
		for(int i = 0; i < 4; ++i)
			out.c[i] = t0.c[i] * (KV_OPTION(VERTEX_COLOR) ? std::max(0.0, a[kR + i]) : fixed(KVGPU_ST_COLOR + i / 2, i % 2, 15, 12));
		if(KV_OPTION(KILL_ALPHA) && out.c[3] < 0.01) return false;
		const double fog = KV_OPTION(FOG) ? table(KVGPU_LUT_FOG, KV_OPTION(FOG_BANK), a[kFog]) : 0;
		const uint32_t mode = KV_OPTION(MODE);
		if(mode == KVGPU_MODE_LIT)
		{
			const double k = KV_OPTION(LIGHT) ? light(a) : 0;
			for(int i = 0; i < 3; ++i)
			{
				double v = out.c[i] * (fixed(KVGPU_ST_AMBIENT + i / 2, i % 2, 16, 12) + k * fixed(KVGPU_ST_LIGHT + i / 2, i % 2, 16, 12));
				if(KV_OPTION(EMISSION)) v += t1.c[i] * fixed(KVGPU_ST_EMISSION, 0, 16, 12);
				out.c[i] = gamma(v + (fixed(KVGPU_ST_FOG_COLOR + i / 2, i % 2, 13, 12) - v) * fog);
			}
		}
		else if(mode == KVGPU_MODE_BLEND)
		{
			const double opacity = fixed(KVGPU_ST_OPACITY, 0, 13, 12) * (1 - fog);
			const uint32_t mix = KV_OPTION(MIX);
			const double rest = mix == KVGPU_MIX_TO_ONE ? 1 - opacity : mix == KVGPU_MIX_TO_HALF ? (1 - opacity) / 2 : 0;
			for(int i = 0; i < 3; ++i) out.c[i] = mix == KVGPU_MIX_ALPHA_ONLY ? gamma(out.c[i]) : gamma(out.c[i]) * opacity + rest;
			if(mix >= KVGPU_MIX_ALPHA_ONLY) out.c[3] *= opacity;
		}
		else
			for(int i = 0; i < 3; ++i) out.c[i] = gamma(out.c[i]);
		if(KV_OPTION(OPAQUE)) out.c[3] = 1;
		return true;
	}

	static void cube(const double* d, int& face, double& u, double& v)
	{
		const double m[3] = { std::fabs(d[0]), std::fabs(d[1]), std::fabs(d[2]) };
		const int axis = m[0] >= m[1] && m[0] >= m[2] ? 0 : m[1] >= m[2] ? 1 : 2;
		const bool neg = d[axis] < 0;
		face = 2 * axis + (neg ? 1 : 0);
		const double s = axis == 0 ? (neg ? d[2] : -d[2]) : axis == 1 ? d[0] : (neg ? -d[0] : d[0]);
		const double t = axis == 1 ? (neg ? -d[2] : d[2]) : -d[1];
		u = m[axis] > 0 ? 0.5 + 0.5 * s / m[axis] : 0.5;
		v = m[axis] > 0 ? 0.5 + 0.5 * t / m[axis] : 0.5;
	}

	void triangle(const RefVertex& v0, const RefVertex& v1, const RefVertex& v2)
	{
		const RefVertex* v[3] = { &v0, &v1, &v2 };
		double x[3], y[3], z[3], iw[3];
		for(int i = 0; i < 3; ++i)
		{
			if(!(v[i]->clip[3] > 0)) return;
			iw[i] = 1 / v[i]->clip[3];
			x[i] = std::floor((real(KVGPU_ST_VIEWPORT + 1) + real(KVGPU_ST_VIEWPORT) * v[i]->clip[0] * iw[i]) * 256 + 0.5) / 256;
			y[i] = std::floor((real(KVGPU_ST_VIEWPORT + 3) + real(KVGPU_ST_VIEWPORT + 2) * v[i]->clip[1] * iw[i]) * 256 + 0.5) / 256;
			z[i] = v[i]->clip[2] * iw[i] * 0.5 + 0.5;
		}
		double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
		const uint32_t raster = state.w[KVGPU_ST_RASTER], cull = KV_FIELD(raster, KVGPU_RASTER_CULL);
		if(area == 0 || (area > 0 && cull == KVGPU_CULL_CW) || (area < 0 && cull == KVGPU_CULL_CCW)) return;
		if(area < 0)
		{
			area = -area;
			std::swap(v[1], v[2]); std::swap(x[1], x[2]); std::swap(y[1], y[2]); std::swap(z[1], z[2]); std::swap(iw[1], iw[2]);
		}
		++counters.triangles_setup;
		const double zx = ((z[1] - z[0]) * (y[2] - y[0]) - (z[2] - z[0]) * (y[1] - y[0])) / area;
		const double zy = ((z[2] - z[0]) * (x[1] - x[0]) - (z[1] - z[0]) * (x[2] - x[0])) / area;
		const double offset = KV_FIELD(raster, KVGPU_RASTER_OFFSET) ?
			real(KVGPU_ST_OFFSET_UNITS) + real(KVGPU_ST_OFFSET_SLOPE) * std::max(std::fabs(zx), std::fabs(zy)) : 0;
		// Edge weights and their slopes.
		double ex[3], ey[3];
		bool edge_inside[3];
		for(int i = 0; i < 3; ++i)
		{
			const int from = (i + 1) % 3, to = (i + 2) % 3;
			ex[i] = -(y[to] - y[from]);
			ey[i] = x[to] - x[from];
			edge_inside[i] = ex[i] > 0 || (ex[i] == 0 && ey[i] > 0);
		}
		const Rect c = state.clip(), tile = state.tile();
		const int x0 = std::max(c.x0, static_cast<int>(std::floor(std::min({ x[0], x[1], x[2] }) - 1)));
		const int x1 = std::min(c.x1, static_cast<int>(std::ceil(std::max({ x[0], x[1], x[2] }) + 1)));
		const int y0 = std::max(c.y0, static_cast<int>(std::floor(std::min({ y[0], y[1], y[2] }) - 1)));
		const int y1 = std::min(c.y1, static_cast<int>(std::ceil(std::max({ y[0], y[1], y[2] }) + 1)));
		const bool test = KV_FIELD(raster, KVGPU_RASTER_DEPTH_TEST) != 0;
		for(int py = y0; py < y1; ++py)
			for(int px = x0; px < x1; ++px)
			{
				double e[3], s = 0, sx = 0, sy = 0;
				bool inside = true;
				for(int i = 0; i < 3; ++i)
				{
					const int from = (i + 1) % 3;
					e[i] = ey[i] * (py + 0.5 - y[from]) + ex[i] * (px + 0.5 - x[from]);
					inside = inside && (e[i] > 0 || (e[i] == 0 && edge_inside[i]));
					s += e[i] * iw[i]; sx += ex[i] * iw[i]; sy += ey[i] * iw[i];
				}
				if(!inside) continue;
				++counters.fragments;
				const double depth_value = z[0] + zx * (px + 0.5 - x[0]) + zy * (py + 0.5 - y[0]) + offset;
				const uint32_t zi = static_cast<uint32_t>(std::min(std::floor(clamp01(depth_value) * 16777216), 16777215.0));
				uint32_t& stored = depth_at(px - tile.x0, py - tile.y0);
				if(test && !depth_passes(KV_FIELD(raster, KVGPU_RASTER_COMPARE), zi, stored)) continue;
				if(KV_OPTION(DITHER) && dither_kills(state, px, py)) continue;
				++counters.shaded;
				double a[kAttributes], ax[2], ay[2];
				const double b1 = e[1] * iw[1] / s, b2 = e[2] * iw[2] / s;
				for(int i = 0; i < kAttributes; ++i)
					a[i] = v[0]->a[i] + b1 * (v[1]->a[i] - v[0]->a[i]) + b2 * (v[2]->a[i] - v[0]->a[i]);
				const uint32_t size = state.w[KVGPU_ST_TEX0_SIZE];
				const double texels[2] = { KV_FIELD(size, KVGPU_TEX0_SIZE_W) + 1.0, KV_FIELD(size, KVGPU_TEX0_SIZE_H) + 1.0 };
				for(int i = 0; i < 2; ++i)
				{
					const double d1 = v[1]->a[i] - v[0]->a[i], d2 = v[2]->a[i] - v[0]->a[i], d = a[i] - v[0]->a[i];
					ax[i] = (ex[1] * iw[1] * d1 + ex[2] * iw[2] * d2 - d * sx) / s * texels[i];
					ay[i] = (ey[1] * iw[1] * d1 + ey[2] * iw[2] * d2 - d * sy) / s * texels[i];
				}
				const double rho2 = std::max(ax[0] * ax[0] + ax[1] * ax[1], ay[0] * ay[0] + ay[1] * ay[1]);
				const double lod = rho2 > 0 ? 0.5 * std::log2(rho2) : -64;
				Rgba t0 = { { 1, 1, 1, 1 } }, t1 = t0, out;
				if(KV_OPTION(TEX0))
				{
					if(KV_FIELD(state.w[KVGPU_ST_TEX0_MODE], KVGPU_TEX0_MODE_CUBE))
					{
						int face; double u, w;
						cube(&a[kQx], face, u, w);
						t0 = sample(0, face, u, w, -64);
					}
					else t0 = sample(0, 0, a[kU], a[kV], lod);
				}
				if(KV_OPTION(TEX1)) t1 = sample(1, 0, a[kU], a[kV], lod);
				if(!shade(a, t0, t1, out)) continue;
				uint32_t& cell = color_at(px - tile.x0, py - tile.y0);
				uint32_t result = 0;
				for(int i = 0; i < 4; ++i)
				{
					const double src = clamp01(out.c[i]), alpha = clamp01(out.c[3]), d = ((cell >> (8 * i)) & 255) / 255.0;
					double r = src;
					switch(KV_FIELD(raster, KVGPU_RASTER_BLEND))
					{
					case KVGPU_BLEND_ADD: r = src + d; break;
					case KVGPU_BLEND_MUL: r = src * d; break;
					case KVGPU_BLEND_MULX2: r = 2 * src * d; break;
					case KVGPU_BLEND_ALPHA: r = src * alpha + d * (1 - alpha); break;
					case KVGPU_BLEND_PREMUL: r = src + d * (1 - alpha); break;
					default: break;
					}
					const uint32_t byte = (raster >> (KVGPU_RASTER_COLOR_MASK_SHIFT + i)) & 1 ?
						static_cast<uint32_t>(clamp01(r) * 255 + 0.5) : (cell >> (8 * i)) & 255;
					result |= byte << (8 * i);
				}
				cell = result;
				if(test && KV_FIELD(raster, KVGPU_RASTER_DEPTH_WRITE)) stored = zi;
				++counters.written;
			}
	}

	void draw(uint32_t count) override
	{
		const uint32_t vertex_count = state.w[KVGPU_ST_VERTEX_COUNT];
		std::vector<uint16_t> indices(count);
		std::vector<float> data(vertex_count * 18u);
		if((count && !memory.read(state.address(KVGPU_ST_INDEX_BASE), &indices[0], count * 2u)) ||
			!memory.read(state.address(KVGPU_ST_VERTEX_BASE), &data[0], data.size() * 4u))
		{ fail(KVGPU_ERR_BUS, state.w[KVGPU_ST_VERTEX_BASE]); return; }
		for(uint32_t i = 0; i < count; i += 3)
		{
			std::vector<RefVertex> polygon;
			for(int k = 0; k < 3; ++k)
			{
				if(indices[i + k] >= vertex_count) { fail(KVGPU_ERR_INDEX, indices[i + k]); return; }
				polygon.push_back(transform(&data[indices[i + k] * 18u]));
			}
			++counters.triangles_in;
			for(int plane = 0; plane < 6 && !polygon.empty(); ++plane)
			{
				std::vector<RefVertex> next;
				for(size_t k = 0; k < polygon.size(); ++k)
				{
					const RefVertex &p = polygon[k], &q = polygon[(k + 1) % polygon.size()];
					const double dp = distance(p, plane), dq = distance(q, plane);
					if(dp >= 0) next.push_back(p);
					if((dp < 0) == (dq < 0)) continue;
					RefVertex r;
					const double t = dp / (dp - dq);
					for(int j = 0; j < 4; ++j) r.clip[j] = p.clip[j] + t * (q.clip[j] - p.clip[j]);
					for(int j = 0; j < kAttributes; ++j) r.a[j] = p.a[j] + t * (q.a[j] - p.a[j]);
					next.push_back(r);
				}
				polygon.swap(next);
			}
			for(size_t k = 2; k < polygon.size(); ++k) triangle(polygon[0], polygon[k - 1], polygon[k]);
		}
	}
};

} // namespace

std::unique_ptr<Gpu> make_ref_gpu(Memory& memory) { return std::unique_ptr<Gpu>(new RefGpu(memory)); }

} // namespace kv
