// SPDX-License-Identifier: Apache-2.0
#include "effects.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace kvgpu {

namespace {

const int kCell = 8;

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

} // namespace

std::vector<uint16_t> EffectGrid::triangles(int width, int height)
{
	width_ = width;
	height_ = height;
	columns_ = (width + kCell - 1) / kCell + 1;
	rows_ = (height + kCell - 1) / kCell + 1;
	fixed_.assign(static_cast<size_t>(columns_) * rows_, Fixed());
	nodes_.assign(fixed_.size(), Node());
	std::fill(maps_, maps_ + 3, 0);
	const float w = static_cast<float>(width), h = static_cast<float>(height);
	for(size_t i = 0; i < fixed_.size(); ++i)
	{
		Fixed& f = fixed_[i];
		f.u = std::min(1.0f, static_cast<float>(i % columns_ * kCell) / w);
		f.v = std::min(1.0f, static_cast<float>(i / columns_ * kCell) / h);
		const float dx = (0.5f - f.u) * w, dy = (0.5f - f.v) * h, length = std::max(std::sqrt(dx * dx + dy * dy), 0.0001f);
		f.to_center[0] = dx / length;
		f.to_center[1] = dy / length;
		f.distance = length;
	}
	// In strips so narrow that the GPU still has the row above in its vertex cache.
	const int kStrip = 12;
	std::vector<uint16_t> out;
	for(int first = 0; first < columns_ - 1; first += kStrip)
		for(int y = 0; y < rows_ - 1; ++y)
			for(int x = first; x < std::min(first + kStrip, columns_ - 1); ++x)
			{
				const uint16_t a = static_cast<uint16_t>(y * columns_ + x), b = static_cast<uint16_t>(a + columns_);
				const uint16_t cell[6] = { a, static_cast<uint16_t>(a + 1), b, b, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(b + 1) };
				out.insert(out.end(), cell, cell + 6);
			}
	return out;
}

void EffectGrid::update(const EffectParameters& p)
{
	const Image* const maps[3] = { p.amplitude[0], p.amplitude[1], p.zoom_map };
	const bool distorts = p.distorts(), blurs = p.blurs();
	bool same = true;
	for(int i = 0; i < 3 && distorts; ++i) same &= maps[i] != nullptr && maps[i]->id != 0 && maps[i]->id == maps_[i];
	if(!same)
	{
		for(Fixed& f : fixed_)
		{
			float a[3];
			for(int k = 0; k < 2; ++k)
			{
				sample(maps[k], f.u, f.v, a);
				f.amplitude[k][0] = a[0];
				f.amplitude[k][1] = a[1];
			}
			sample(maps[2], f.u, f.v, f.zoom);
		}
		for(int i = 0; i < 3; ++i) maps_[i] = maps[i] ? maps[i]->id : 0;
	}
	const float w = static_cast<float>(width_), h = static_cast<float>(height_), aspect = h / w; // texel.x / texel.y
	const float strength = p.wave * 0.04f, half_u = 0.5f / w, half_v = 0.5f / h;
	for(size_t i = 0; i < fixed_.size(); ++i)
	{
		const Fixed& f = fixed_[i];
		Node& n = nodes_[i];
		n = Node{ f.u, f.v, 0, 0 };
		if(distorts)
		{
			const float pull = 2.0f * 0.6f * f.zoom[2] * p.zoom;
			const float ax = (f.amplitude[0][0] * (1 - p.blend) + f.amplitude[1][0] * p.blend) * strength;
			const float ay = (f.amplitude[0][1] * (1 - p.blend) + f.amplitude[1][1] * p.blend) * strength;
			n.u += (f.zoom[0] - 0.5f) * pull * aspect;
			n.v += (f.zoom[1] - 0.5f) * pull;
			const float wave_x = n.u / aspect * 0.6f, wave_y = n.v * 0.6f;
			n.u += std::sin(p.time + wave_y) * ax * aspect;
			n.v += std::sin(p.time + wave_x * 1.83f) * ay;
			// The engine limits the center before it adds the steps.
			n.u = std::max(std::min(f.u, half_u), std::min(std::max(f.u, 1 - half_u), n.u));
			n.v = std::max(std::min(f.v, half_v), std::min(std::max(f.v, 1 - half_v), n.v));
		}
		if(blurs)
		{
			const float length = std::max(0.0f, f.distance * 2 / w - p.blur_start) * p.blur_size * 0.6666666667f;
			n.step_u = f.to_center[0] * length;
			n.step_v = f.to_center[1] * length * w / h;
		}
	}
}

void EffectGrid::vertices(int side, std::vector<Vertex>& out) const
{
	out.resize(nodes_.size());
	for(size_t i = 0; i < nodes_.size(); ++i)
	{
		const Node& n = nodes_[i];
		out[i] = Vertex{ { fixed_[i].u * 2 - 1, 1 - fixed_[i].v * 2, 0, 1 }, { 0, 0, 1 }, { 1, 1, 1, 1 },
			{ n.u + n.step_u * side, n.v + n.step_v * side, 0 }, { 0, 0, 0, 0 } };
	}
}

std::function<double(double)> effect_tone(const EffectParameters& p, int channel)
{
	return [&p, channel](double v) {
		if(p.tones())
		{
			float tone[3];
			sample(p.sepia_map, static_cast<float>(v), 0.5f, tone);
			v = v * (1 - p.sepia) + tone[channel] * p.sepia;
		}
		return p.curve ? p.curve(v) : v;
	};
}

} // namespace kvgpu
