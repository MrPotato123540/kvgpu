// SPDX-License-Identifier: Apache-2.0
// Screen effects: the fast version against the plain one (byte for byte) and
// the plain one against the engine's program in double precision.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <functional>

#include "../effects.h"

using namespace kvgpu;

namespace {

const int kWidth = 640, kHeight = 360;

Image picture(int w, int h, const std::function<double(double, double, int)>& f)
{
	Image m;
	m.width = w;
	m.height = h;
	m.rgba.resize(static_cast<size_t>(w) * h * 4, 255);
	for(int y = 0; y < h; ++y)
		for(int x = 0; x < w; ++x)
			for(int k = 0; k < 3; ++k)
				m.rgba[(static_cast<size_t>(y) * w + x) * 4 + k] = static_cast<uint8_t>(std::max(0.0, std::min(1.0, f((x + 0.5) / w, (y + 0.5) / h, k))) * 255 + 0.5);
	return m;
}

struct Color { double c[3]; };
Color texture(const Image& m, double u, double v)
{
	const double x = std::max(0.0, std::min(m.width - 1.0, u * m.width - 0.5)), y = std::max(0.0, std::min(m.height - 1.0, v * m.height - 0.5));
	const int x0 = static_cast<int>(x), y0 = static_cast<int>(y), x1 = std::min(x0 + 1, m.width - 1), y1 = std::min(y0 + 1, m.height - 1);
	Color r;
	for(int k = 0; k < 3; ++k)
	{
		auto t = [&](int px, int py) { return m.rgba[(static_cast<size_t>(py) * m.width + px) * 4 + k] / 255.0; };
		const double fx = x - x0, fy = y - y0;
		r.c[k] = (t(x0, y0) * (1 - fx) + t(x1, y0) * fx) * (1 - fy) + (t(x0, y1) * (1 - fx) + t(x1, y1) * fx) * fy;
	}
	return r;
}

// What the shader computes, for one pixel.
Color shader(const Image& scene, const EffectParameters& p, int px, int py)
{
	const double tx = 1.0 / kWidth, ty = 1.0 / kHeight, u = (px + 0.5) * tx, v = (py + 0.5) * ty, aspect = tx / ty;
	auto cu = [&](double s) { return std::max(tx / 2, std::min(1 - tx / 2, s)); };
	auto cv = [&](double t) { return std::max(ty / 2, std::min(1 - ty / 2, t)); };
	double s = u, t = v;
	if(p.wave > 0.0001f || p.zoom > 0.0001f)
	{
		const Color a = texture(*p.amplitude[0], u, v), b = texture(*p.amplitude[1], u, v), z = texture(*p.zoom_map, u, v);
		s += (z.c[0] - 0.5) * 1.2 * z.c[2] * p.zoom * aspect;
		t += (z.c[1] - 0.5) * 1.2 * z.c[2] * p.zoom;
		const double wx = s / aspect * 0.6, wy = t * 0.6;
		s += std::sin(p.time + wy) * (a.c[0] * (1 - p.blend) + b.c[0] * p.blend) * p.wave * 0.04 * aspect;
		t += std::sin(p.time + wx * 1.83) * (a.c[1] * (1 - p.blend) + b.c[1] * p.blend) * p.wave * 0.04;
	}
	s = cu(s);
	t = cv(t);
	Color r = texture(scene, s, t);
	if(p.blur_size > 0.0001f)
	{
		const double dx = (0.5 - u) / tx, dy = (0.5 - v) / ty, d = std::max(std::sqrt(dx * dx + dy * dy), 0.0001);
		const double l = std::max(0.0, d * 2 * tx - p.blur_start) * p.blur_size / tx * 0.6666666667 / d;
		const Color a = texture(scene, cu(s - dx * l * tx), cv(t - dy * l * ty)), b = texture(scene, cu(s + dx * l * tx), cv(t + dy * l * ty));
		for(int k = 0; k < 3; ++k) r.c[k] = r.c[k] * 0.4545454545 + (a.c[k] + b.c[k]) * 0.2727272727;
	}
	if(p.sepia > 0.0001f) for(int k = 0; k < 3; ++k) r.c[k] = r.c[k] * (1 - p.sepia) + texture(*p.sepia_map, r.c[k], 0.5).c[k] * p.sepia;
	if(p.curve) for(double& c : r.c) c = p.curve(c);
	return r;
}

} // namespace

int main()
{
	const Image scene = picture(kWidth, kHeight, [](double x, double y, int k) {
		const double brick = std::fmod(x * 16 + (static_cast<int>(y * 18) & 1) * 0.5, 1.0) < 0.08 || std::fmod(y * 18, 1.0) < 0.12 ? 0.25 : 0.8;
		return brick * (0.5 + 0.5 * std::sin(x * 9 + k)) * (1.2 - y);
	});
	const Image amplitude[2] = { picture(128, 128, [](double x, double y, int k) { return 0.5 + 0.5 * std::sin(x * 12 + k * 2) * std::cos(y * 9); }),
		picture(64, 64, [](double x, double y, int k) { return 0.5 + 0.5 * std::cos(x * 7 - k) * std::sin(y * 11); }) };
	const Image zoom = picture(128, 128, [](double x, double y, int k) { return k == 0 ? 1 - x : k == 1 ? 1 - y : 1 - 2 * std::hypot(x - 0.5, y - 0.5); });
	const Image sepia = picture(256, 1, [](double x, double, int k) { return std::pow(x, 0.7 + 0.2 * k) * (1 - 0.15 * k); });
	const struct { const char* name; float wave, zoom, blur, start, sepia; bool gamma; } cases[] = { { "nothing", 0, 0, 0, 0, 0, false }, { "distortion", 1, 0.3f, 0, 0, 0, false },
		{ "radial blur", 0, 0, 0.1f, 0.2f, 0, false }, { "sepia", 0, 0, 0, 0, 0.8f, false }, { "everything", 0.7f, 0.5f, 0.05f, 0, 0.5f, true } };
	int failures = 0;
	for(const auto& c : cases)
	{
		EffectParameters p;
		p.time = 12.3f;
		p.blend = 0.3f;
		p.wave = c.wave;
		p.zoom = c.zoom;
		p.blur_size = c.blur;
		p.blur_start = c.start;
		p.sepia = c.sepia;
		p.amplitude[0] = &amplitude[0];
		p.amplitude[1] = &amplitude[1];
		p.zoom_map = &zoom;
		p.sepia_map = &sepia;
		if(c.gamma) p.curve = [](double v) { return std::pow(v, 1 / 2.2); };
		std::vector<uint8_t> fast(kWidth * kHeight * 4), plain(fast.size());
		const auto start = std::chrono::steady_clock::now();
		const EffectPlan plan(kWidth, kHeight, p);
		const auto planned = std::chrono::steady_clock::now();
		plan.run(&scene.rgba[0], kWidth * 4, &fast[0], 0, kHeight);
		const auto end = std::chrono::steady_clock::now();
		for(int y = 0; y < kHeight; y += 40) plan.run_plain(&scene.rgba[0], kWidth * 4, &plain[0], y, y + 40);
		int largest = 0;
		double error = 0;
		for(size_t i = 0; i < fast.size(); ++i) largest = std::max(largest, std::abs(fast[i] - plain[i]));
		for(int y = 0; y < kHeight; ++y)
			for(int x = 0; x < kWidth; ++x)
			{
				const Color r = shader(scene, p, x, y);
				const uint8_t* got = &plain[((y >> 2) * (kWidth / 4) + (x >> 2)) * 64 + ((y & 3) * 4 + (x & 3)) * 4];
				for(int k = 0; k < 3; ++k) error += (got[k] - r.c[k] * 255) * (got[k] - r.c[k] * 255);
			}
		const double psnr = 10 * std::log10(255.0 * 255.0 * kWidth * kHeight * 3 / std::max(error, 1e-9));
		const bool good = largest <= 1 && psnr >= 40;
		printf("%-12s fast against plain: largest difference %d; against the shader: %.1f dB; %.2f + %.2f ms%s\n", c.name, largest, psnr,
			std::chrono::duration<double, std::milli>(planned - start).count(), std::chrono::duration<double, std::milli>(end - planned).count(), good ? "" : "  FAILED");
		failures += !good;
	}
#if defined(__aarch64__)
	printf("NEON version\n");
#else
	printf("no NEON on this machine: both versions are the plain one\n");
#endif
	return failures != 0;
}
