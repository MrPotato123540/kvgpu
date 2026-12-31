// SPDX-License-Identifier: Apache-2.0
// The stages of the hardware, bit exact. Test benches compare each RTL module
// with the function of the same stage. docs/SPEC.md explains the numbers.
#ifndef KVGPU_KVMODEL_H
#define KVGPU_KVMODEL_H

#include <vector>

#include "fp.h"
#include "gpu.h"

namespace kv {

typedef __int128 int128;

enum { kU, kV, kQx, kQy, kQz, kNx, kNy, kNz, kR, kG, kB, kA, kFog, kAttributes };

// kv_geom, vertex part: clip position and attributes.
struct Vertex { f32 clip[4]; f32 a[kAttributes]; };
Vertex transform_vertex(const State& state, const f32 in[18]);

// kv_geom, clipper: the polygon left of a triangle, 0 or 3..9 corners.
std::vector<Vertex> clip_triangle(const Vertex& a, const Vertex& b, const Vertex& c);

struct ScreenVertex { int32_t x, y; f32 z, iw; f32 a[kAttributes]; };
ScreenVertex project(const State& state, const Vertex& v);

// value = m * 2^e with 2048 <= m < 4096, or m = 0.
struct Mini { bool neg; int e; uint32_t m; };

struct Attribute { int32_t m0, m1, m2; int e; }; // (m0 + b1 m1 + b2 m2) * 2^(e - 23)

// kv_geom, triangle setup. Positions are relative to the tile's first pixel.
struct Triangle
{
	Rect box;
	int64_t e[3], ex[3], ey[3]; // edge functions; covered when e + bias >= 0
	int bias[3];                // 0 or -1
	uint32_t q[3];              // 1/w of the corners, common scale 2^s_exp
	int128 n1, n1x, n1y, n2, n2x, n2y, s, sx, sy;
	int s_exp;                  // 1/w sum = s * 2^s_exp
	int64_t z, zx, zy;          // depth, 40 fraction bits, 56 bits
	Attribute a[kAttributes];
	Mini gux, guy, gvx, gvy, gsx, gsy; // slopes for the mip level
};
bool setup_triangle(const State& state, const ScreenVertex& a, const ScreenVertex& b, const ScreenVertex& c, Triangle& t);

// kv_raster: one covered pixel.
struct Pixel { int x, y; uint32_t z; int128 n1, n2, s; };
void rasterize(const Triangle& t, std::vector<Pixel>& out);

// kv_interp: attributes of one pixel.
struct Fragment
{
	uint32_t b1, b2;       // u0.24, 2^24 allowed
	int32_t v[kAttributes]; // m0 + b1 m1 + b2 m2, before scaling
	int lod;               // 1/64 levels
};
Fragment interpolate(const State& state, const Triangle& t, const Pixel& p);

// kv_tex.
struct Texel { int c[4]; }; // u1.12
void decode_block(int format, const uint8_t* bytes, uint8_t rgba[16][4]);
struct TexRequest { int unit; int face; uint32_t u, v; int lod; }; // u, v: see texture_coordinate
uint32_t texture_coordinate(int32_t value, int e, bool clamp); // u0.24, or u1.24 up to 1 when clamped
struct TexFootprint { int level, x[2], y[2], wu, wv; };
TexFootprint texture_footprint(const State& state, const TexRequest& r);
uint64_t texture_block_address(const State& state, int unit, int face, int level, int bx, int by);
Texel filter_texels(const uint8_t t00[4], const uint8_t t10[4], const uint8_t t01[4], const uint8_t t11[4], int wu, int wv);

// kv_frag.
struct Light { int k; }; // u1.16
int light_amount(const State& state, const Triangle& t, const Fragment& f);
void cube_coordinates(const Triangle& t, const Fragment& f, int& face, uint32_t& u, uint32_t& v);
int lut_lookup(const uint32_t* table, uint32_t coordinate); // coordinate u0.16
bool dither_kills(const State& state, int screen_x, int screen_y);
// Returns false when the pixel is dropped.
bool shade(const State& state, const Triangle& t, const Fragment& f, const Texel& t0, const Texel& t1, uint32_t& rgba);

// kv_zrop.
bool depth_passes(int compare, uint32_t z, uint32_t stored);
uint32_t blend(int mode, uint32_t source, uint32_t destination);

// Lets a test bench see what the fixed function geometry produced.
class DrawObserver
{
public:
	virtual ~DrawObserver() {}
	virtual void begin(Gpu& gpu, Memory& memory) = 0; // tile memory and state before the draw
	virtual void triangle(const Triangle& t) = 0;
	virtual void end(Gpu& gpu) = 0;                   // tile memory after it
};
extern DrawObserver* draw_observer;

#ifdef KVGPU_PRECISION_STUDY
enum { kCutWeight, kCutFine, kCutCoarse, kCutLight, kCutColor, kPrecisionPoints };
extern int precision_drop[kPrecisionPoints];
#endif

} // namespace kv
#endif
