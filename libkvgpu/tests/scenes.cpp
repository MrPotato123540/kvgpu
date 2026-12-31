// SPDX-License-Identifier: Apache-2.0
#include "scenes.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../../spec/gen/kvgpu_regs.h"

namespace kvgpu {

const SceneInfo kScenes[] = {
	{ "triangle", "one triangle of one color" },
	{ "cube", "a cube with a texture and a light" },
	{ "triangles", "colored triangles, edges, depth, culling" },
	{ "textures", "all texture formats, mip levels, repeat and clamp" },
	{ "room", "room with a point light, a cone light, fog, emission and alpha test" },
	{ "blending", "all blend and opacity modes, dithering" },
	{ "sky", "cube map behind a landscape that crosses every clip plane" },
	{ "interface", "many small quads across the tile borders" },
};
const int kSceneCount = static_cast<int>(sizeof(kScenes) / sizeof(kScenes[0]));

namespace {

struct Vertex { float position[4], normal[3], color[4], texcoord[3], tangent[4]; };
static_assert(sizeof(Vertex) == 72, "vertex layout");

struct Matrix // rows, column vectors
{
	float m[16];
	Matrix operator*(const Matrix& o) const
	{
		Matrix r;
		for(int i = 0; i < 4; ++i)
			for(int j = 0; j < 4; ++j)
			{
				r.m[i * 4 + j] = 0;
				for(int k = 0; k < 4; ++k) r.m[i * 4 + j] += m[i * 4 + k] * o.m[k * 4 + j];
			}
		return r;
	}
};
Matrix identity() { return Matrix{ { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } }; }
Matrix translation(float x, float y, float z) { Matrix r = identity(); r.m[3] = x; r.m[7] = y; r.m[11] = z; return r; }
Matrix scaling(float x, float y, float z) { Matrix r = identity(); r.m[0] = x; r.m[5] = y; r.m[10] = z; return r; }
Matrix rotation_x(float a) { Matrix r = identity(); r.m[5] = r.m[10] = std::cos(a); r.m[9] = std::sin(a); r.m[6] = -r.m[9]; return r; }
Matrix rotation_y(float a) { Matrix r = identity(); r.m[0] = r.m[10] = std::cos(a); r.m[2] = std::sin(a); r.m[8] = -r.m[2]; return r; }
Matrix perspective(float fov, float aspect, float n, float f)
{
	const float t = 1 / std::tan(fov / 2);
	return Matrix{ { t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, (f + n) / (n - f), 2 * f * n / (n - f), 0, 0, -1, 0 } };
}
Matrix screen(float w, float h) { return Matrix{ { 2 / w, 0, 0, -1, 0, -2 / h, 0, 1, 0, 0, -1, 0, 0, 0, 0, 1 } }; }

class Random
{
public:
	explicit Random(uint32_t seed) : s_(seed) {}
	uint32_t next() { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return s_; }
	float unit() { return static_cast<float>(next() >> 8) / 16777216.0f; }
	float range(float a, float b) { return a + (b - a) * unit(); }

private:
	uint32_t s_;
};

struct Mesh
{
	std::vector<Vertex> v;
	std::vector<uint16_t> i;
	void quad(const float (&corner)[4][3], const float (&normal)[3], const float (&color)[4], float u, float w, int steps = 1)
	{
		const size_t base = v.size();
		for(int y = 0; y <= steps; ++y)
			for(int x = 0; x <= steps; ++x)
			{
				const float s = static_cast<float>(x) / steps, t = static_cast<float>(y) / steps;
				Vertex p = {};
				for(int k = 0; k < 3; ++k)
				{
					p.position[k] = (corner[0][k] * (1 - s) + corner[1][k] * s) * (1 - t) + (corner[3][k] * (1 - s) + corner[2][k] * s) * t;
					p.normal[k] = normal[k];
				}
				p.position[3] = 1;
				memcpy(p.color, color, 16);
				p.texcoord[0] = s * u; p.texcoord[1] = t * w;
				v.push_back(p);
			}
		for(int y = 0; y < steps; ++y)
			for(int x = 0; x < steps; ++x)
			{
				const uint16_t a = static_cast<uint16_t>(base + static_cast<size_t>(y * (steps + 1) + x)), b = static_cast<uint16_t>(a + steps + 1);
				for(int k : { 0, 1, 2 }) i.push_back(static_cast<uint16_t>(k == 0 ? a : k == 1 ? a + 1 : b + 1));
				for(int k : { 0, 1, 2 }) i.push_back(static_cast<uint16_t>(k == 0 ? a : k == 1 ? b + 1 : b));
			}
	}
	// Axis-aligned box, counter-clockwise from outside, or from inside.
	void box(float x, float y, float z, bool inside, float repeat, int steps)
	{
		static const int axes[6][3] = { { 0, 1, 2 }, { 0, 2, 1 }, { 1, 2, 0 }, { 1, 0, 2 }, { 2, 0, 1 }, { 2, 1, 0 } };
		const float size[3] = { x, y, z };
		for(int f = 0; f < 6; ++f)
		{
			const int n = axes[f][0], a = axes[f][1], b = axes[f][2];
			const float side = f & 1 ? -1.0f : 1.0f;
			float corner[4][3], normal[3] = { 0, 0, 0 };
			normal[n] = inside ? -side : side;
			for(int k = 0; k < 4; ++k)
			{
				const int order = inside ? 3 - k : k;
				corner[k][n] = side * size[n];
				corner[k][a] = (order == 1 || order == 2 ? 1.0f : -1.0f) * size[a];
				corner[k][b] = (order >= 2 ? 1.0f : -1.0f) * size[b];
			}
			const float white[4] = { 1, 1, 1, 1 };
			quad(corner, normal, white, repeat, repeat, steps);
		}
	}
};

typedef std::vector<uint8_t> Bytes;

Bytes pattern(int size, int kind, uint32_t seed)
{
	Bytes p(static_cast<size_t>(size) * size * 4);
	Random random(seed);
	for(int y = 0; y < size; ++y)
		for(int x = 0; x < size; ++x)
		{
			const float s = static_cast<float>(x) / size, t = static_cast<float>(y) / size;
			float r, g, b, a = 1;
			if(kind == 0) // tiles with joints
			{
				const bool joint = (x * 8 / size * size / 8 == x) || (y * 8 / size * size / 8 == y);
				const float shade = joint ? 0.35f : 0.7f + 0.25f * std::sin(40 * s) * std::cos(35 * t);
				r = shade; g = shade * 0.85f; b = shade * 0.7f;
			}
			else if(kind == 1) // discs with a transparent surrounding
			{
				const float dx = std::fmod(s * 4, 1.0f) - 0.5f, dy = std::fmod(t * 4, 1.0f) - 0.5f, d = std::sqrt(dx * dx + dy * dy);
				r = 0.9f - d; g = 0.4f + d; b = 0.3f; a = std::max(0.0f, std::min(1.0f, (0.42f - d) * 12 + 0.5f));
			}
			else // gradient
			{
				r = s; g = t; b = 0.5f + 0.5f * std::sin(12 * (s + t)); a = 0.25f + 0.75f * s;
			}
			const float noise = random.range(-0.03f, 0.03f);
			const float c[4] = { r + noise, g + noise, b + noise, a };
			for(int k = 0; k < 4; ++k) p[(static_cast<size_t>(y) * size + x) * 4 + k] = static_cast<uint8_t>(std::max(0.0f, std::min(1.0f, c[k])) * 255 + 0.5f);
		}
	return p;
}

Bytes half(const Bytes& p, int size)
{
	const int n = std::max(1, size / 2);
	Bytes r(static_cast<size_t>(n) * n * 4);
	for(int y = 0; y < n; ++y)
		for(int x = 0; x < n; ++x)
			for(int k = 0; k < 4; ++k)
			{
				int sum = 0;
				for(int i = 0; i < 4; ++i) sum += p[(static_cast<size_t>(std::min(2 * y + (i >> 1), size - 1)) * size + std::min(2 * x + (i & 1), size - 1)) * 4 + k];
				r[(static_cast<size_t>(y) * n + x) * 4 + k] = static_cast<uint8_t>((sum + 2) / 4);
			}
	return r;
}

// A plain encoder: extremes of the block along the brightest channel.
Bytes compress(const Bytes& p, int size, int format)
{
	const int blocks = (size + 3) / 4;
	Bytes out;
	for(int by = 0; by < blocks; ++by)
		for(int bx = 0; bx < blocks; ++bx)
		{
			int texel[16][4], low = 0, high = 0, amin = 255, amax = 0;
			auto brightness = [&](int i) { return texel[i][0] * 2 + texel[i][1] * 5 + texel[i][2]; };
			for(int i = 0; i < 16; ++i)
			{
				const int x = std::min(bx * 4 + i % 4, size - 1), y = std::min(by * 4 + i / 4, size - 1);
				for(int k = 0; k < 4; ++k) texel[i][k] = p[(static_cast<size_t>(y) * size + x) * 4 + k];
				if(brightness(i) < brightness(low)) low = i;
				if(brightness(i) > brightness(high)) high = i;
				amin = std::min(amin, texel[i][3]); amax = std::max(amax, texel[i][3]);
			}
			auto pack = [&](int i) { return static_cast<uint32_t>((texel[i][0] >> 3) << 11 | (texel[i][1] >> 2) << 5 | texel[i][2] >> 3); };
			uint32_t c0 = pack(high), c1 = pack(low);
			const bool cut = format == KVGPU_FORMAT_BC1 && amin < 128;
			if(cut ? c0 > c1 : c0 < c1) { std::swap(c0, c1); std::swap(low, high); }
			if(format == KVGPU_FORMAT_BC2)
				for(int i = 0; i < 16; i += 2) out.push_back(static_cast<uint8_t>((texel[i][3] >> 4) | (texel[i + 1][3] & 0xf0)));
			if(format == KVGPU_FORMAT_BC3)
			{
				// Six-step mode for every other block.
				const bool six = ((bx + by) & 1) != 0;
				const int a0 = six ? amin : amax, a1 = six ? amax : amin;
				out.push_back(static_cast<uint8_t>(a0)); out.push_back(static_cast<uint8_t>(a1));
				uint64_t bits = 0;
				for(int i = 0; i < 16; ++i)
				{
					int best = 0, error = 1 << 20;
					for(int k = 0; k < 8; ++k)
					{
						const int v = k == 0 ? a0 : k == 1 ? a1 : a0 > a1 ? ((8 - k) * a0 + (k - 1) * a1 + 3) / 7 : k < 6 ? ((6 - k) * a0 + (k - 1) * a1 + 2) / 5 : k == 6 ? 0 : 255;
						if(std::abs(v - texel[i][3]) < error) { error = std::abs(v - texel[i][3]); best = k; }
					}
					bits |= static_cast<uint64_t>(best) << (3 * i);
				}
				for(int i = 0; i < 6; ++i) out.push_back(static_cast<uint8_t>(bits >> (8 * i)));
			}
			uint32_t indices = 0;
			const int from = brightness(high), to = brightness(low);
			for(int i = 0; i < 16; ++i)
			{
				uint32_t code;
				if(cut) code = texel[i][3] < 128 ? 3u : std::abs(brightness(i) - from) * 3 < std::abs(to - from) ? 0u : std::abs(brightness(i) - to) * 3 < std::abs(to - from) ? 1u : 2u;
				else
				{
					static const uint32_t order[4] = { 0, 2, 3, 1 };
					code = from == to || c0 == c1 ? 0u : order[std::max(0, std::min(3, static_cast<int>(std::floor(3.0f * (brightness(i) - from) / (to - from) + 0.5f))))];
				}
				indices |= code << (2 * i);
			}
			for(uint32_t c : { c0, c1 }) { out.push_back(static_cast<uint8_t>(c)); out.push_back(static_cast<uint8_t>(c >> 8)); }
			for(int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(indices >> (8 * i)));
		}
	return out;
}

class Frame
{
public:
	Frame(Backend& backend, int width, int height) : context(backend, width, height)
	{
		TextureDesc d;
		d.width = 640; d.height = 360;
		target = context.create_texture(d, nullptr, true);
		projection = perspective(1.1f, 640.0f / 360.0f, 0.1f, 60.0f);
		view = identity();
	}
	~Frame()
	{
		for(Texture* t : textures) context.destroy_texture(t);
		context.destroy_texture(target);
	}
	bool ready() const { return target != nullptr && context.displayed().cpu != nullptr; }

	Texture* texture(int size, int kind, int format, uint32_t seed = 7, bool cube = false)
	{
		TextureDesc d;
		d.format = format; d.width = d.height = size; d.cube = cube;
		d.levels = 1;
		while((size >> d.levels) > 0) ++d.levels;
		std::vector<Bytes> data;
		for(int face = 0; face < (cube ? 6 : 1); ++face)
		{
			Bytes p = pattern(size, kind, seed + static_cast<uint32_t>(face));
			if(cube) for(size_t i = 0; i < p.size(); i += 4) p[i + static_cast<size_t>(face % 3)] = static_cast<uint8_t>(face < 3 ? 255 : 30);
			for(int level = 0, s = size; level < d.levels; ++level, s = std::max(1, s / 2))
			{
				data.push_back(format == KVGPU_FORMAT_RGBA8 ? p : compress(p, s, format));
				p = half(p, s);
			}
		}
		std::vector<const void*> levels;
		for(const Bytes& b : data) levels.push_back(&b[0]);
		textures.push_back(context.create_texture(d, &levels[0]));
		return textures.back();
	}

	Draw base(const Matrix& model) const
	{
		const Matrix clip = projection * view * model;
		const Matrix eye = view * model;
		Draw d;
		memcpy(d.clip, clip.m, sizeof(d.clip));
		for(int i = 0; i < 4; ++i) d.fog_row[i] = -eye.m[8 + i] / 14.0f; // from 2 to 16
		d.fog_row[3] -= 2 / 14.0f;
		for(int i = 0; i < 3; ++i) for(int j = 0; j < 3; ++j) d.normal[i * 3 + j] = model.m[i * 4 + j];
		d.viewport = d.scissor = Rect{ 0, 0, 640, 360 };
		d.cull = KVGPU_CULL_CW;
		d.compare = KVGPU_COMPARE_LEQUAL;
		d.depth_test = d.depth_write = true;
		d.sampler[0].mipmaps = d.sampler[1].mipmaps = true;
		return d;
	}
	// Light at p with radius r in world space.
	static void place_light(Draw& d, const Matrix& model, const float (&p)[3], float r)
	{
		for(int i = 0; i < 3; ++i)
			for(int j = 0; j < 4; ++j) d.light[i * 4 + j] = (model.m[i * 4 + j] - (j == 3 ? p[i] : 0)) / r;
		d.light_on = true;
	}
	void draw(Draw d, const Mesh& mesh)
	{
		d.vertices = context.stream(&mesh.v[0], mesh.v.size() * sizeof(Vertex));
		d.indices = context.stream(&mesh.i[0], mesh.i.size() * 2);
		d.vertex_count = static_cast<uint32_t>(mesh.v.size());
		d.index_count = static_cast<uint32_t>(mesh.i.size());
		context.draw(d);
	}

	Context context;
	Texture* target;
	Matrix projection, view;
	std::vector<Texture*> textures;
};

void tables(Context& c)
{
	c.set_table(KVGPU_LUT_RADIAL, 0, make_table([](double x) { return (1 - x) * (1 - 0.5 * x); }));
	c.set_table(KVGPU_LUT_SPOT, 0, make_table([](double x) { return 1 - x * x; }));
	c.set_table(KVGPU_LUT_FOG, 0, make_table([](double x) { return 0.9 * std::sqrt(x); }));
	c.set_table(KVGPU_LUT_GAMMA, 0, make_table([](double x) { return std::pow(x, 1 / 1.4); }));
}

void triangle(Frame& f)
{
	Mesh m;
	const float corners[3][2] = { { -0.6f, -0.7f }, { 0.7f, -0.5f }, { 0.1f, 0.8f } };
	for(int i = 0; i < 3; ++i)
	{
		Vertex v = {};
		v.position[0] = corners[i][0]; v.position[1] = corners[i][1]; v.position[3] = 1;
		m.v.push_back(v);
		m.i.push_back(static_cast<uint16_t>(i));
	}
	Draw d = f.base(identity());
	memcpy(d.clip, identity().m, sizeof(d.clip));
	d.mode = KVGPU_MODE_COPY;
	d.cull = KVGPU_CULL_NONE;
	d.vertex_color = false;
	d.color[0] = 0.9f; d.color[1] = 0.6f; d.color[2] = 0.1f;
	f.draw(d, m);
}

void cube(Frame& f)
{
	f.view = translation(0, 0, -3.5f);
	const Matrix model = rotation_x(0.5f) * rotation_y(0.7f);
	const float lamp[3] = { -1.5f, 2.0f, 2.5f };
	Mesh m;
	m.box(1, 1, 1, false, 1, 4);
	Draw d = f.base(model);
	d.mode = KVGPU_MODE_LIT;
	d.texture[0] = f.texture(128, 2, KVGPU_FORMAT_BC3);
	d.ambient[0] = d.ambient[1] = d.ambient[2] = 0.1f;
	Frame::place_light(d, model, lamp, 6);
	d.light_color[0] = 1.8f; d.light_color[1] = 1.7f; d.light_color[2] = 1.5f;
	f.draw(d, m);
}

void triangles(Frame& f)
{
	Random random(3);
	Mesh m;
	for(int i = 0; i < 400; ++i)
	{
		const float x = random.range(-1.1f, 1.1f), y = random.range(-1.1f, 1.1f), size = i % 7 == 0 ? 1.5f : random.range(0.01f, 0.3f);
		for(int k = 0; k < 3; ++k)
		{
			Vertex v = {};
			const float w = random.range(0.5f, 4.0f);
			v.position[0] = (x + random.range(-size, size)) * w; v.position[1] = (y + random.range(-size, size)) * w;
			v.position[2] = random.range(-1.0f, 1.0f) * w; v.position[3] = w;
			for(int c = 0; c < 4; ++c) v.color[c] = random.unit();
			m.i.push_back(static_cast<uint16_t>(m.v.size()));
			m.v.push_back(v);
		}
	}
	// A closed fan: neighbours share edges, pixels must not be missed or doubled.
	const uint16_t center = static_cast<uint16_t>(m.v.size());
	for(int i = 0; i <= 24; ++i)
	{
		Vertex v = {};
		if(i) { v.position[0] = 0.45f * std::cos(i * 0.2618f); v.position[1] = 0.7f * std::sin(i * 0.2618f); }
		v.position[2] = -0.999f; v.position[3] = 1;
		v.color[0] = v.color[1] = v.color[2] = 0.25f; v.color[3] = 1;
		m.v.push_back(v);
		if(i > 1) for(int k : { 0, i - 1, i }) m.i.push_back(static_cast<uint16_t>(center + k));
	}
	for(int k : { 0, 24, 1 }) m.i.push_back(static_cast<uint16_t>(center + k));
	Draw d = f.base(identity());
	memcpy(d.clip, identity().m, sizeof(d.clip));
	d.mode = KVGPU_MODE_COPY;
	d.cull = KVGPU_CULL_NONE;
	f.draw(d, m);
	d.blend = KVGPU_BLEND_ADD;
	d.vertex_color = false;
	d.color[0] = 0.02f; d.color[1] = 0.015f; d.color[2] = 0.03f;
	d.cull = KVGPU_CULL_CCW;
	d.depth_write = false;
	d.compare = KVGPU_COMPARE_GREATER;
	d.scissor = Rect{ 101, 53, 377, 201 };
	f.draw(d, m);
}

void textured(Frame& f)
{
	f.view = translation(0, -0.6f, -1.2f) * rotation_x(0.35f);
	for(int i = 0; i < 4; ++i)
	{
		Mesh m;
		const float x = -2.4f + 1.25f * i, white[4] = { 1, 1, 1, 1 }, up[3] = { 0, 1, 0 }, front[3] = { 0, 0, 1 };
		const float floor[4][3] = { { x, 0, 1.5f }, { x + 1.1f, 0, 1.5f }, { x + 1.1f, 0, -12 }, { x, 0, -12 } };
		m.quad(floor, up, white, 2, 24);
		const float wall[4][3] = { { x, 0.1f, -1 }, { x + 1.1f, 0.1f, -1 }, { x + 1.1f, 1.4f, -1 }, { x, 1.4f, -1 } };
		m.quad(wall, front, white, 1.5f, 1.5f);
		Draw d = f.base(identity());
		d.mode = KVGPU_MODE_COPY;
		d.texture[0] = f.texture(i == 3 ? 256 : 128, i == 0 ? 1 : i == 1 ? 0 : 2, i);
		d.sampler[0].clamp_u = i == 2;
		d.sampler[0].nearest = i == 1;
		d.kill_tex0 = i == 0;
		f.draw(d, m);
	}
}

void room(Frame& f)
{
	f.view = rotation_y(0.4f) * translation(0.8f, -0.1f, -3.2f);
	Mesh shell, crate;
	shell.box(4, 2, 5, true, 4, 6);
	crate.box(0.5f, 0.5f, 0.5f, false, 1, 1);
	Texture* wall = f.texture(256, 0, KVGPU_FORMAT_BC1), *wood = f.texture(128, 2, KVGPU_FORMAT_BC3), *glow = f.texture(64, 1, KVGPU_FORMAT_BC2);
	const float lamp[3] = { -1.5f, 1.2f, -1.0f }, torch[3] = { 1.8f, 1.6f, 1.5f };
	for(int i = 0; i < 6; ++i)
	{
		const Matrix model = i == 0 ? identity() : translation(-2.5f + 1.1f * i, -1.4f + 0.3f * (i % 2), -2.5f + 0.7f * (i % 3)) * rotation_y(0.5f * i) * scaling(1, 1 + 0.2f * i, 1);
		Draw d = f.base(model);
		d.mode = KVGPU_MODE_LIT;
		d.texture[0] = i == 0 ? wall : wood;
		d.fog = true;
		d.fog_color[0] = 0.10f; d.fog_color[1] = 0.12f; d.fog_color[2] = 0.18f;
		d.ambient[0] = 0.08f; d.ambient[1] = 0.09f; d.ambient[2] = 0.12f;
		if(i % 3 != 2)
		{
			Frame::place_light(d, model, i % 2 ? torch : lamp, i % 2 ? 6.0f : 4.5f);
			d.light_color[0] = 2.2f; d.light_color[1] = 1.7f; d.light_color[2] = 1.1f;
			if(i % 2)
			{
				d.spot = true;
				const float axis[3] = { 0.55f, 0.5f, 0.67f }, length = std::sqrt(0.55f * 0.55f + 0.5f * 0.5f + 0.67f * 0.67f);
				for(int k = 0; k < 3; ++k) d.spot_axis[k] = axis[k] / length;
				d.spot_cos = 0.8f;
			}
		}
		if(i == 2 || i == 5) { d.texture[1] = glow; d.emission_on = true; d.emission = 1.5f; }
		if(i == 3) { d.texture[1] = glow; d.kill_tex1 = true; d.cull = KVGPU_CULL_NONE; }
		if(i == 4) { d.dither = true; d.coverage = 0.6f; }
		f.draw(d, i == 0 ? shell : crate);
		if(i == 0) // a stain on the walls: same triangles, moved towards the viewer
		{
			d.texture[0] = f.texture(64, 1, KVGPU_FORMAT_BC3, 11);
			d.blend = KVGPU_BLEND_ALPHA;
			d.kill_alpha = true;
			d.depth_write = false;
			d.offset = true;
			d.offset_units = -4.0f / 16777216.0f; d.offset_slope = -1;
			f.draw(d, shell);
		}
	}
}

void blending(Frame& f)
{
	Mesh back;
	const float white[4] = { 1, 1, 1, 1 }, front[3] = { 0, 0, 1 };
	const float corners[4][3] = { { -4, -2.3f, -4 }, { 4, -2.3f, -4 }, { 4, 2.3f, -4 }, { -4, 2.3f, -4 } };
	back.quad(corners, front, white, 5, 3);
	Draw d = f.base(identity());
	d.mode = KVGPU_MODE_COPY;
	d.texture[0] = f.texture(128, 0, KVGPU_FORMAT_BC1);
	f.draw(d, back);
	static const int blends[5] = { KVGPU_BLEND_ADD, KVGPU_BLEND_MUL, KVGPU_BLEND_MULX2, KVGPU_BLEND_ALPHA, KVGPU_BLEND_PREMUL };
	Texture* smoke = f.texture(64, 1, KVGPU_FORMAT_BC3), *glass = f.texture(64, 2, KVGPU_FORMAT_RGBA8);
	for(int i = 0; i < 15; ++i)
	{
		Mesh m;
		const float x = -2.6f + 1.1f * (i % 5), y = -1.5f + 1.05f * (i / 5), z = -3.5f + 0.4f * (i % 3);
		const float c[4][3] = { { x, y, z }, { x + 1, y, z }, { x + 1, y + 0.95f, z - 0.4f }, { x, y + 0.95f, z - 0.4f } };
		const float tint[4] = { 1, 0.8f + 0.04f * i, 0.6f, 0.9f };
		m.quad(c, front, tint, 1, 1);
		d = f.base(identity());
		d.mode = KVGPU_MODE_BLEND;
		d.depth_write = false;
		d.blend = blends[i % 5];
		d.mix = i % 5;
		d.opacity = 0.3f + 0.05f * i;
		d.fog = i >= 5;
		d.gamma = i >= 10;
		d.dither = i == 7 || i == 13;
		d.coverage = 0.5f;
		d.texture[0] = i % 2 ? smoke : glass;
		f.draw(d, m);
	}
}

void sky(Frame& f)
{
	f.view = rotation_x(0.12f) * rotation_y(0.7f) * translation(0, -0.8f, 0);
	Mesh box;
	box.box(1, 1, 1, true, 1, 1);
	for(Vertex& v : box.v) for(int k = 0; k < 3; ++k) v.texcoord[k] = v.position[k];
	const Matrix saved = f.view;
	f.view = rotation_x(0.12f) * rotation_y(0.7f);
	Draw d = f.base(identity());
	f.view = saved;
	for(int k = 0; k < 4; ++k) d.clip[8 + k] = d.clip[12 + k]; // z = w: farthest
	d.mode = KVGPU_MODE_SKY;
	d.vertex_color = false;
	d.color[0] = 0.8f; d.color[1] = 0.9f; d.color[2] = 1.0f;
	d.depth_write = false;
	d.cull = KVGPU_CULL_NONE;
	d.texture[0] = f.texture(64, 2, KVGPU_FORMAT_BC3, 21, true);
	d.sampler[0].clamp_u = d.sampler[0].clamp_v = true;
	d.sampler[0].mipmaps = false;
	f.draw(d, box);
	Mesh land;
	const int n = 24;
	Random random(9);
	for(int y = 0; y <= n; ++y)
		for(int x = 0; x <= n; ++x)
		{
			Vertex v = {};
			v.position[0] = (x - n / 2) * 6.0f; v.position[2] = (y - n / 2) * 6.0f;
			v.position[1] = random.range(-1.0f, 0.3f) + 0.02f * (std::fabs(v.position[0]) + std::fabs(v.position[2]));
			v.position[3] = 1;
			v.normal[1] = 1;
			v.color[0] = v.color[1] = v.color[2] = v.color[3] = 1;
			v.texcoord[0] = x * 2.0f; v.texcoord[1] = y * 2.0f;
			land.v.push_back(v);
			if(x < n && y < n)
			{
				const uint16_t a = static_cast<uint16_t>(y * (n + 1) + x), b = static_cast<uint16_t>(a + n + 1);
				for(int k : { static_cast<int>(a), static_cast<int>(b), a + 1, a + 1, static_cast<int>(b), b + 1 }) land.i.push_back(static_cast<uint16_t>(k));
			}
		}
	d = f.base(identity());
	d.mode = KVGPU_MODE_LIT;
	d.ambient[0] = 0.6f; d.ambient[1] = 0.7f; d.ambient[2] = 0.5f;
	d.fog = true;
	d.fog_color[0] = 0.4f; d.fog_color[1] = 0.5f; d.fog_color[2] = 0.6f;
	d.texture[0] = f.texture(256, 0, KVGPU_FORMAT_BC1);
	f.draw(d, land);
}

// Drawn directly on the display, so it crosses the tiles.
void interface(Frame& f, int width, int height)
{
	const Matrix clip = screen(static_cast<float>(width), static_cast<float>(height));
	Texture* icons = f.texture(64, 1, KVGPU_FORMAT_RGBA8);
	Random random(5);
	for(int pass = 0; pass < 3; ++pass)
	{
		Mesh m;
		for(int i = 0; i < 120; ++i)
		{
			const float x = random.range(-20, static_cast<float>(width)), y = random.range(-20, static_cast<float>(height));
			const float w = random.range(3, pass == 0 ? 400.0f : 60.0f), h = random.range(3, pass == 0 ? 90.0f : 60.0f);
			const float c[4][3] = { { x, y, 0 }, { x + w, y, 0 }, { x + w, y + h, 0 }, { x, y + h, 0 } }, n[3] = { 0, 0, 1 };
			const float color[4] = { random.unit(), random.unit(), random.unit(), random.range(0.2f, 1.0f) };
			m.quad(c, n, color, 1, 1);
		}
		Draw d;
		memcpy(d.clip, clip.m, sizeof(d.clip));
		d.mode = KVGPU_MODE_COPY;
		d.viewport = d.scissor = Rect{ 0, 0, width, height };
		if(pass == 2) d.scissor = Rect{ width / 4 + 1, height / 4 + 3, width / 2, height / 2 };
		d.blend = KVGPU_BLEND_ALPHA;
		if(pass) { d.texture[0] = icons; d.sampler[0].clamp_u = d.sampler[0].clamp_v = true; }
		f.draw(d, m);
	}
}

} // namespace

bool render_scene(Backend& backend, int scene, int width, int height, std::vector<uint32_t>& picture, std::vector<uint32_t>* commands)
{
	Frame f(backend, width, height);
	if(!f.ready()) return false;
	const float background[4] = { 0.05f, 0.05f, 0.08f, 1 };
	f.context.set_target(f.target);
	tables(f.context);
	f.context.clear(Rect{ 0, 0, 640, 360 }, background, true, 1.0f);
	void (*const scenes[])(Frame&) = { triangle, cube, triangles, textured, room, blending, sky };
	if(scene < static_cast<int>(sizeof(scenes) / sizeof(scenes[0]))) scenes[scene](f);
	f.context.set_target(nullptr);
	tables(f.context);
	Mesh full;
	const float white[4] = { 1, 1, 1, 1 }, normal[3] = { 0, 0, 1 }, w = static_cast<float>(width), h = static_cast<float>(height);
	const float corners[4][3] = { { 0, 0, 0 }, { w, 0, 0 }, { w, h, 0 }, { 0, h, 0 } };
	full.quad(corners, normal, white, 1, 1);
	Draw d;
	memcpy(d.clip, screen(w, h).m, sizeof(d.clip));
	d.mode = KVGPU_MODE_COPY;
	d.viewport = d.scissor = Rect{ 0, 0, width, height };
	d.texture[0] = f.target;
	d.sampler[0].clamp_u = d.sampler[0].clamp_v = true;
	d.gamma = d.covers_target = true;
	f.draw(d, full);
	if(scene == kSceneCount - 1) interface(f, width, height);
	if(!f.context.present() || !f.context.wait_idle()) return false;
	if(commands) *commands = f.context.last_commands();
	picture.resize(static_cast<size_t>(width) * height);
	memcpy(&picture[0], f.context.displayed_pixels(), picture.size() * 4);
	return true;
}

} // namespace kvgpu
