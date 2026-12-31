// SPDX-License-Identifier: Apache-2.0
// Random triangles that went through the model's setup.
#ifndef KVGPU_TB_TRIANGLES_H
#define KVGPU_TB_TRIANGLES_H

#include "../model/kvmodel.h"
#include "tb.h"

namespace tb {

inline void set_field(uint32_t& word, int shift, uint32_t value) { word |= value << shift; }

inline void random_target(kv::State& s, int max_w = 640, int max_h = 360)
{
	const int w = 8 * range(1, max_w / 8), h = 4 * range(1, max_h / 4), x = 8 * range(0, 160), y = range(0, 720);
	s.w[KVGPU_ST_TILE_POS] = static_cast<uint32_t>(x | (y << 16));
	s.w[KVGPU_ST_TILE_SIZE] = static_cast<uint32_t>(w | (h << 16));
	const bool all = chance(70);
	const int x0 = all ? 0 : range(0, x + w), y0 = all ? 0 : range(0, y + h);
	s.w[KVGPU_ST_SCISSOR_MIN] = static_cast<uint32_t>(x0 | (y0 << 16));
	s.w[KVGPU_ST_SCISSOR_MAX] = all ? 0x0fff0fffu : static_cast<uint32_t>(range(x0, 4095) | (range(y0, 4095) << 16));
}
inline float real_(float lo, float hi) { return lo + (hi - lo) * static_cast<float>(bits(24)) / 16777216.0f; }
inline kv::f32 real(float lo, float hi) { return kv::fp(real_(lo, hi)); }

// A triangle near the tile; size is about the reach of its corners in pixels.
inline bool random_triangle(const kv::State& s, kv::Triangle& t)
{
	const kv::Rect tile = s.tile();
	const int reach = 1 << range(1, 11), snap = chance(30) ? 255 : 0;
	const int cx = range(tile.x0, tile.x1), cy = range(tile.y0, tile.y1);
	kv::ScreenVertex v[3];
	const int spread = range(0, 12);
	for(kv::ScreenVertex& p : v)
	{
		p.x = (std::max(-524288, std::min(524287, (cx + range(-reach, reach)) * 256 + range(0, 255)))) & ~snap;
		p.y = (std::max(-524288, std::min(524287, (cy + range(-reach, reach)) * 256 + range(0, 255)))) & ~snap;
		p.z = real(0, 1);
		p.iw = kv::fp_scale2(real(1, 2), range(-spread, 0) - 3);
		for(int i = 0; i < kv::kAttributes; ++i) p.a[i] = chance(10) ? 0 : kv::fp_scale2(real(-1, 1), range(-3, 6));
	}
	return kv::setup_triangle(s, v[0], v[1], v[2], t);
}

} // namespace tb
#endif
