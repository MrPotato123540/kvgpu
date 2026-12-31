// SPDX-License-Identifier: Apache-2.0
// Full screen effects on the CPU: image distortion, radial blur and sepia.
//
// They follow the engine's SceneEffectsComposite and ImageTrailAccum programs
// at the resolution of the scene. The displacement and the blur step change
// slowly, so they are computed for every fourth pixel and interpolated; the
// picture itself is sampled with integers. The NEON and the plain version
// give the same bytes.
#ifndef KVGPU_EFFECTS_H
#define KVGPU_EFFECTS_H

#include <cstdint>
#include <functional>
#include <vector>

namespace kvgpu {

struct Image
{
	int width = 0, height = 0;
	std::vector<uint8_t> rgba;
};

struct EffectParameters
{
	float time = 0, blend = 0;             // of the two amplitude maps
	float wave = 0, zoom = 0;              // strength of the distortion
	float blur_size = 0, blur_start = 0;
	float sepia = 0;
	const Image* amplitude[2] = {};
	const Image* zoom_map = nullptr;
	const Image* sepia_map = nullptr;
	// Applied last, 0..1 to 0..1. Doing it here keeps dark colors from being
	// rounded to 8 bits before they are brightened.
	std::function<double(double)> curve;
	bool any() const { return wave > 0.0001f || zoom > 0.0001f || blur_size > 0.0001f || sepia > 0.0001f; }
};

class EffectPlan
{
public:
	EffectPlan(int width, int height, const EffectParameters& parameters);
	// source: rows of RGBA8 pixels. blocks: 4x4 blocks as the GPU reads them.
	// y0 and y1 are multiples of 4, so several threads can share a picture.
	void run(const uint8_t* source, int pitch, uint8_t* blocks, int y0, int y1) const;
	void run_plain(const uint8_t* source, int pitch, uint8_t* blocks, int y0, int y1) const;

private:
	struct Node { int32_t x, y, step_x, step_y; }; // 1/256 pixel
	Node interpolate(int x, int y) const;
	int width_, height_, columns_;
	bool blur_, toned_;
	std::vector<Node> nodes_;
	uint8_t tone_[3][4081]; // for 0..255 in steps of 1/16
};

} // namespace kvgpu
#endif
