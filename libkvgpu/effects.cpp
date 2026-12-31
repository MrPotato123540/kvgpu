// SPDX-License-Identifier: Apache-2.0
#include "effects.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

#if defined(__ARM_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#define KVGPU_NEON 1
#endif

namespace kvgpu {

namespace {

// Bilinear, clamped to the edges, 0..1.
void sample(const Image* image, float u, float v, float (&out)[3])
{
	out[0] = out[1] = out[2] = 0;
	if(image == nullptr || image->rgba.empty()) return;
	const float x = std::max(0.0f, std::min(static_cast<float>(image->width - 1), u * image->width - 0.5f));
	const float y = std::max(0.0f, std::min(static_cast<float>(image->height - 1), v * image->height - 0.5f));
	const int x0 = static_cast<int>(x), y0 = static_cast<int>(y), x1 = std::min(x0 + 1, image->width - 1), y1 = std::min(y0 + 1, image->height - 1);
	const float fx = x - x0, fy = y - y0;
	auto texel = [&](int px, int py, int k) { return image->rgba[(static_cast<size_t>(py) * image->width + px) * 4 + k] * (1.0f / 255.0f); };
	for(int k = 0; k < 3; ++k)
		out[k] = (texel(x0, y0, k) * (1 - fx) + texel(x1, y0, k) * fx) * (1 - fy) + (texel(x0, y1, k) * (1 - fx) + texel(x1, y1, k) * fx) * fy;
}
int32_t to_fixed(float v) { return static_cast<int32_t>(std::floor(std::max(-1e6f, std::min(1e6f, v)) * 256.0f + 0.5f)); }

const int kSide = 70, kMiddle = 116; // 3/11, 5/11 and 3/11 of 256

} // namespace

EffectPlan::EffectPlan(int width, int height, const EffectParameters& p) : width_(width), height_(height), columns_(width / 4 + 2),
	blur_(p.blur_size > 0.0001f), toned_(p.sepia > 0.0001f || p.curve), nodes_(static_cast<size_t>(columns_) * (height / 4 + 2))
{
	const float w = static_cast<float>(width), h = static_cast<float>(height), aspect = h / w; // texel.x / texel.y
	const bool distort = p.wave > 0.0001f || p.zoom > 0.0001f;
	for(size_t i = 0; i < nodes_.size() && (distort || blur_); ++i)
	{
		Node& node = nodes_[i];
		const float x = static_cast<float>(i % columns_ * 4), y = static_cast<float>(i / columns_ * 4);
		const float u = (x + 0.5f) / w, v = (y + 0.5f) / h;
		if(distort)
		{
			float a[2][3], zoom[3];
			for(int k = 0; k < 2; ++k) sample(p.amplitude[k], u, v, a[k]);
			sample(p.zoom_map, u, v, zoom);
			const float strength = p.wave * 0.04f, pull = 2.0f * 0.6f * zoom[2] * p.zoom;
			const float ax = (a[0][0] * (1 - p.blend) + a[1][0] * p.blend) * strength, ay = (a[0][1] * (1 - p.blend) + a[1][1] * p.blend) * strength;
			float s = u + (zoom[0] - 0.5f) * pull * aspect, t = v + (zoom[1] - 0.5f) * pull;
			const float wave_x = s / aspect * 0.6f, wave_y = t * 0.6f;
			s += std::sin(p.time + wave_y) * ax * aspect;
			t += std::sin(p.time + wave_x * 1.83f) * ay;
			node.x = to_fixed((s - u) * w);
			node.y = to_fixed((t - v) * h);
		}
		if(blur_)
		{
			const float dx = (0.5f - u) * w, dy = (0.5f - v) * h, distance = std::max(std::sqrt(dx * dx + dy * dy), 0.0001f);
			const float length = std::max(0.0f, distance * 2 / w - p.blur_start) * p.blur_size * w * 0.6666666667f / distance;
			node.step_x = to_fixed(dx * length);
			node.step_y = to_fixed(dy * length);
		}
	}
	for(int i = 0; i <= 4080 && toned_; ++i)
	{
		float tone[3];
		const float v = i / 4080.0f;
		sample(p.sepia_map, v, 0.5f, tone);
		for(int k = 0; k < 3; ++k)
		{
			double c = p.sepia > 0.0001f ? v * (1 - p.sepia) + tone[k] * p.sepia : v;
			if(p.curve) c = p.curve(c);
			tone_[k][i] = static_cast<uint8_t>(std::max(0.0, std::min(1.0, c)) * 255 + 0.5);
		}
	}
}

EffectPlan::Node EffectPlan::interpolate(int x, int y) const
{
	const Node* n = &nodes_[static_cast<size_t>(y >> 2) * columns_ + (x >> 2)];
	const int fx = x & 3, fy = y & 3, weight[4] = { (4 - fx) * (4 - fy), fx * (4 - fy), (4 - fx) * fy, fx * fy };
	const Node* corner[4] = { n, n + 1, n + columns_, n + columns_ + 1 };
	Node r = { 8, 8, 8, 8 };
	for(int i = 0; i < 4; ++i)
	{
		r.x += corner[i]->x * weight[i];
		r.y += corner[i]->y * weight[i];
		r.step_x += corner[i]->step_x * weight[i];
		r.step_y += corner[i]->step_y * weight[i];
	}
	return Node{ r.x >> 4, r.y >> 4, r.step_x >> 4, r.step_y >> 4 };
}

void EffectPlan::run_plain(const uint8_t* source, int pitch, uint8_t* blocks, int y0, int y1) const
{
	const int32_t last_x = (width_ - 1) * 256, last_y = (height_ - 1) * 256;
	auto limit = [](int32_t v, int32_t last) { return std::max(0, std::min(last, v)); };
	// 8.8 fixed point result.
	auto bilinear = [&](int32_t px, int32_t py, uint32_t (&c)[4]) {
		px = limit(px, last_x);
		py = limit(py, last_y);
		const uint32_t fx = px & 255, fy = py & 255;
		const uint8_t* a = source + static_cast<ptrdiff_t>(py >> 8) * pitch + (px >> 8) * 4;
		const uint8_t* b = a + ((py >> 8) + 1 < height_ ? pitch : 0);
		const int right = (px >> 8) + 1 < width_ ? 4 : 0;
		for(int k = 0; k < 4; ++k)
			c[k] = ((a[k] * (256 - fx) + a[k + right] * fx) * (256 - fy) + (b[k] * (256 - fx) + b[k + right] * fx) * fy) >> 8;
	};
	for(int y = y0; y < std::min(y1, height_); ++y)
		for(int x = 0; x < width_; ++x)
		{
			const Node n = interpolate(x, y);
			const int32_t px = limit(x * 256 + n.x, last_x), py = limit(y * 256 + n.y, last_y);
			uint32_t c[4], sum[4];
			bilinear(px, py, c);
			if(blur_)
			{
				for(int k = 0; k < 4; ++k) sum[k] = c[k] * kMiddle;
				bilinear(px - n.step_x, py - n.step_y, c);
				for(int k = 0; k < 4; ++k) sum[k] += c[k] * kSide;
				bilinear(px + n.step_x, py + n.step_y, c);
				for(int k = 0; k < 4; ++k) sum[k] += c[k] * kSide;
			}
			else for(int k = 0; k < 4; ++k) sum[k] = c[k] << 8;
			for(uint32_t& s : sum) s >>= 8; // 8.8
			uint8_t* out = blocks + (static_cast<size_t>(y >> 2) * ((width_ + 3) >> 2) + (x >> 2)) * 64 + ((y & 3) * 4 + (x & 3)) * 4;
			for(int k = 0; k < 3; ++k) out[k] = toned_ ? tone_[k][(sum[k] + 8) >> 4] : static_cast<uint8_t>((sum[k] + 128) >> 8);
			out[3] = 255;
		}
}

#ifdef KVGPU_NEON

namespace {

struct Source { const uint8_t* pixels; int pitch; int32x4_t last_x, last_y; int width, height; };

// Four pixels, 8.8 fixed point, two in each half.
inline uint16x8x2_t bilinear(const Source& s, int32x4_t px, int32x4_t py)
{
	const int32x4_t zero = vdupq_n_s32(0);
	px = vminq_s32(vmaxq_s32(px, zero), s.last_x);
	py = vminq_s32(vmaxq_s32(py, zero), s.last_y);
	int32_t x[4], y[4];
	vst1q_s32(x, vshrq_n_s32(px, 8));
	vst1q_s32(y, vshrq_n_s32(py, 8));
	const uint16x4_t fx = vmovn_u32(vreinterpretq_u32_s32(vandq_s32(px, vdupq_n_s32(255)))), fy = vmovn_u32(vreinterpretq_u32_s32(vandq_s32(py, vdupq_n_s32(255))));
	uint8x8_t top[4], bottom[4]; // left and right neighbor
	for(int i = 0; i < 4; ++i)
	{
		const uint8_t* a = s.pixels + static_cast<ptrdiff_t>(y[i]) * s.pitch + x[i] * 4;
		const uint8_t* b = a + (y[i] + 1 < s.height ? s.pitch : 0);
		if(x[i] + 1 < s.width) { top[i] = vld1_u8(a); bottom[i] = vld1_u8(b); }
		else
		{
			uint32_t p, q;
			memcpy(&p, a, 4);
			memcpy(&q, b, 4);
			top[i] = vreinterpret_u8_u32(vdup_n_u32(p));
			bottom[i] = vreinterpret_u8_u32(vdup_n_u32(q));
		}
	}
	uint16x8x2_t r;
	auto one = [&](int i, uint16x4_t wx, uint16x4_t wy) {
		// wx, wy hold the fraction in all lanes.
		const uint16x4_t vx = vsub_u16(vdup_n_u16(256), wx), vy = vsub_u16(vdup_n_u16(256), wy);
		const uint16x8_t t = vmovl_u8(top[i]), b = vmovl_u8(bottom[i]);
		const uint16x4_t h0 = vmla_u16(vmul_u16(vget_low_u16(t), vx), vget_high_u16(t), wx);
		const uint16x4_t h1 = vmla_u16(vmul_u16(vget_low_u16(b), vx), vget_high_u16(b), wx);
		return vshrn_n_u32(vmlal_u16(vmull_u16(h0, vy), h1, wy), 8);
	};
	r.val[0] = vcombine_u16(one(0, vdup_lane_u16(fx, 0), vdup_lane_u16(fy, 0)), one(1, vdup_lane_u16(fx, 1), vdup_lane_u16(fy, 1)));
	r.val[1] = vcombine_u16(one(2, vdup_lane_u16(fx, 2), vdup_lane_u16(fy, 2)), one(3, vdup_lane_u16(fx, 3), vdup_lane_u16(fy, 3)));
	return r;
}

} // namespace

void EffectPlan::run(const uint8_t* source, int pitch, uint8_t* blocks, int y0, int y1) const
{
	if(width_ & 3) { run_plain(source, pitch, blocks, y0, y1); return; }
	const Source s = { source, pitch, vdupq_n_s32((width_ - 1) * 256), vdupq_n_s32((height_ - 1) * 256), width_, height_ };
	const int32x4_t zero = vdupq_n_s32(0);
	static const int32_t kRamp[4] = { 0, 1, 2, 3 };
	const int32x4_t ramp = vld1q_s32(kRamp);
	const uint8x16_t opaque = vreinterpretq_u8_u32(vdupq_n_u32(0xff000000u));
	for(int y = y0; y < std::min(y1, height_); ++y)
	{
		const Node* row = &nodes_[static_cast<size_t>(y >> 2) * columns_];
		uint8_t* out = blocks + static_cast<size_t>(y >> 2) * (width_ >> 2) * 64 + (y & 3) * 16;
		const int32_t fy = y & 3;
		// A node is one vector: displacement, step.
		auto at = [&](int column) {
			const int32x4_t a = vld1q_s32(&row[column].x), b = vld1q_s32(&row[column + columns_].x);
			return vmlaq_n_s32(vmulq_n_s32(a, 4 - fy), b, fy);
		};
		int32x4_t left = at(0);
		for(int x = 0; x < width_; x += 4, out += 64)
		{
			const int32x4_t right = at((x >> 2) + 1), slope = vsubq_s32(right, left), base = vaddq_s32(vshlq_n_s32(left, 2), vdupq_n_s32(8));
			auto field = [&](int32x4_t start, int32x4_t step) { return vshrq_n_s32(vmlaq_s32(start, step, ramp), 4); };
			int32x4_t px = vaddq_s32(field(vdupq_laneq_s32(base, 0), vdupq_laneq_s32(slope, 0)), vshlq_n_s32(vaddq_s32(vdupq_n_s32(x), ramp), 8));
			int32x4_t py = vaddq_s32(field(vdupq_laneq_s32(base, 1), vdupq_laneq_s32(slope, 1)), vdupq_n_s32(y * 256));
			px = vminq_s32(vmaxq_s32(px, zero), s.last_x);
			py = vminq_s32(vmaxq_s32(py, zero), s.last_y);
			const uint16x8x2_t c = bilinear(s, px, py);
			uint16x8_t sums[2]; // 8.8
			if(blur_)
			{
				const int32x4_t sx = field(vdupq_laneq_s32(base, 2), vdupq_laneq_s32(slope, 2)), sy = field(vdupq_laneq_s32(base, 3), vdupq_laneq_s32(slope, 3));
				const uint16x8x2_t a = bilinear(s, vsubq_s32(px, sx), vsubq_s32(py, sy)), b = bilinear(s, vaddq_s32(px, sx), vaddq_s32(py, sy));
				for(int i = 0; i < 2; ++i)
				{
					uint32x4_t l = vmull_n_u16(vget_low_u16(c.val[i]), kMiddle), h = vmull_n_u16(vget_high_u16(c.val[i]), kMiddle);
					l = vmlal_n_u16(vmlal_n_u16(l, vget_low_u16(a.val[i]), kSide), vget_low_u16(b.val[i]), kSide);
					h = vmlal_n_u16(vmlal_n_u16(h, vget_high_u16(a.val[i]), kSide), vget_high_u16(b.val[i]), kSide);
					sums[i] = vcombine_u16(vshrn_n_u32(l, 8), vshrn_n_u32(h, 8));
				}
			}
			else { sums[0] = c.val[0]; sums[1] = c.val[1]; }
			if(toned_)
			{
				uint16_t index[16];
				vst1q_u16(index, vrshrq_n_u16(sums[0], 4));
				vst1q_u16(index + 8, vrshrq_n_u16(sums[1], 4));
				for(int i = 0; i < 16; i += 4)
				{
					for(int k = 0; k < 3; ++k) out[i + k] = tone_[k][index[i + k]];
					out[i + 3] = 255;
				}
			}
			else vst1q_u8(out, vorrq_u8(vcombine_u8(vqrshrn_n_u16(sums[0], 8), vqrshrn_n_u16(sums[1], 8)), opaque));
			left = right;
		}
	}
}

#else

void EffectPlan::run(const uint8_t* source, int pitch, uint8_t* blocks, int y0, int y1) const { run_plain(source, pitch, blocks, y0, y1); }

#endif

} // namespace kvgpu
