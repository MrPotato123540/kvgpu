// SPDX-License-Identifier: Apache-2.0
// Full screen effects on the GPU: image distortion, radial blur and sepia.
//
// They follow the engine's SceneEffectsComposite and ImageTrailAccum programs.
// The GPU has no such program, but the same result comes out of ordinary
// draws: a grid of triangles whose texture coordinates carry the distortion,
// three of them added with weights for the blur, and one draw per color
// channel with its own gamma table for the sepia tone.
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
	uint64_t id = 0; // another number for another picture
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
	// Applied last, 0..1 to 0..1.
	std::function<double(double)> curve;
	bool distorts() const { return wave > 0.0001f || zoom > 0.0001f; }
	bool blurs() const { return blur_size > 0.0001f; }
	bool tones() const { return sepia > 0.0001f; }
	bool any() const { return distorts() || blurs() || tones(); }
};

// Texture coordinates for a grid over a picture, one node every 8 pixels.
class EffectGrid
{
public:
	struct Vertex { float position[4], normal[3], color[4], texcoord[3], tangent[4]; };

	// Triangles, three indices each.
	std::vector<uint16_t> triangles(int width, int height);
	bool fits(int width, int height) const { return width == width_ && height == height_; }
	// side -1, 0 or 1: the three samples of the blur.
	void update(const EffectParameters& parameters);
	void vertices(int side, std::vector<Vertex>& out) const;

private:
	struct Fixed { float u, v, amplitude[2][2], zoom[3], to_center[2], distance; }; // the same in every frame
	struct Node { float u, v, step_u, step_v; };
	int width_ = 0, height_ = 0, columns_ = 0, rows_ = 0;
	uint64_t maps_[3] = {};
	std::vector<Fixed> fixed_;
	std::vector<Node> nodes_;
};

// The tone of one color channel: sepia, then the curve.
std::function<double(double)> effect_tone(const EffectParameters& parameters, int channel);

} // namespace kvgpu
#endif
