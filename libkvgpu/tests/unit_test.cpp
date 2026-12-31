// SPDX-License-Identifier: Apache-2.0
// Texture formats against known answers, and tiled against untiled drawing.
// usage: unit_test [BACKEND...]   (default: model ref)
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../../spec/gen/kvgpu_regs.h"
#include "scenes.h"

using namespace kvgpu;

namespace {

typedef std::vector<uint8_t> Bytes;
struct Vertex { float position[4], normal[3], color[4], texcoord[3], tangent[4]; };

int failures = 0;

// Draws one quad over a whole w x h target. corner holds the texture
// coordinates of the top left, top right, bottom right and bottom left.
Bytes draw_quad(Context& context, Texture* texture, int w, int h, const float corner[4][3], bool sky, bool mipmaps)
{
	TextureDesc desc;
	desc.format = KVGPU_FORMAT_RGBA8;
	desc.width = w;
	desc.height = h;
	Texture* target = context.create_texture(desc, nullptr, true);
	Vertex v[4] = {};
	const float place[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
	for(int i = 0; i < 4; ++i)
	{
		v[i].position[0] = place[i][0];
		v[i].position[1] = place[i][1];
		v[i].position[3] = 1;
		for(float& c : v[i].color) c = 1;
		memcpy(v[i].texcoord, corner[i], 12);
	}
	const uint16_t indices[6] = { 0, 1, 2, 0, 2, 3 };
	Draw d;
	d.mode = sky ? KVGPU_MODE_SKY : KVGPU_MODE_COPY;
	d.viewport = d.scissor = Rect{ 0, 0, w, h };
	d.texture[0] = texture;
	d.sampler[0].nearest = true;
	d.sampler[0].mipmaps = mipmaps;
	context.set_target(target);
	const float nothing[4] = { 1, 0, 1, 0 };
	context.clear(d.scissor, nothing, true, 1);
	d.vertices = context.stream(v, sizeof(v));
	d.indices = context.stream(indices, sizeof(indices));
	d.vertex_count = 4;
	d.index_count = 6;
	context.draw(d);
	Bytes out(static_cast<size_t>(w) * h * 4);
	context.read_texture(target, d.scissor, &out[0], w * 4);
	context.set_target(nullptr);
	context.destroy_texture(target);
	return out;
}
const float kWhole[4][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 } };

void expect(const char* what, const Bytes& got, const Bytes& wanted)
{
	for(size_t i = 0; i < wanted.size(); ++i)
	{
		if(got[i] == wanted[i]) continue;
		printf("  FAILED %s: byte %zu is %d, expected %d\n", what, i, got[i], wanted[i]);
		++failures;
		return;
	}
	printf("  %s: %zu bytes as expected\n", what, wanted.size());
}

void one_block(Context& context, const char* what, int format, const Bytes& block, const Bytes& wanted)
{
	TextureDesc desc;
	desc.format = format;
	desc.width = desc.height = 4;
	const void* levels[1] = { &block[0] };
	Texture* t = context.create_texture(desc, levels);
	expect(what, draw_quad(context, t, 4, 4, kWhole, false, false), wanted);
	context.destroy_texture(t);
}

// The same four texels in every row.
Bytes rows(const Bytes& row) { Bytes r; for(int i = 0; i < 4; ++i) r.insert(r.end(), row.begin(), row.end()); return r; }

void formats(Context& context)
{
	Bytes plain;
	for(int i = 0; i < 64; ++i) plain.push_back(static_cast<uint8_t>(i * 37 + 11));
	one_block(context, "RGBA8", KVGPU_FORMAT_RGBA8, plain, plain);

	// Codes 3 2 1 0 in every row are the byte 0x1b, codes 0 1 2 3 are 0xe4.
	// White ffff, red f800, blue 001f, low byte first.
	one_block(context, "BC1, four colors", KVGPU_FORMAT_BC1, { 0xff, 0xff, 0x00, 0xf8, 0x1b, 0x1b, 0x1b, 0x1b },
		rows({ 255, 85, 85, 255, 255, 170, 170, 255, 255, 0, 0, 255, 255, 255, 255, 255 }));
	one_block(context, "BC1, three colors", KVGPU_FORMAT_BC1, { 0x1f, 0x00, 0xff, 0xff, 0xe4, 0xe4, 0xe4, 0xe4 },
		rows({ 0, 0, 255, 255, 255, 255, 255, 255, 128, 128, 255, 255, 0, 0, 0, 0 }));
	one_block(context, "BC2", KVGPU_FORMAT_BC2, { 0x10, 0xf7, 0x10, 0xf7, 0x10, 0xf7, 0x10, 0xf7, 0xff, 0xff, 0x00, 0xf8, 0x1b, 0x1b, 0x1b, 0x1b },
		rows({ 255, 85, 85, 0, 255, 170, 170, 17, 255, 0, 0, 119, 255, 255, 255, 255 }));
	// Alpha codes 0 to 7, twice: 3 bits each, lowest first.
	const Bytes codes = { 0x88, 0xc6, 0xfa, 0x88, 0xc6, 0xfa };
	for(int order = 0; order < 2; ++order)
	{
		Bytes block = { static_cast<uint8_t>(order ? 0 : 255), static_cast<uint8_t>(order ? 255 : 0) };
		block.insert(block.end(), codes.begin(), codes.end());
		// Blue below white: BC3 still uses four colors.
		for(uint8_t b : { 0x1f, 0x00, 0xff, 0xff, 0xe4, 0xe4, 0xe4, 0xe4 }) block.push_back(b);
		const uint8_t alpha[2][8] = { { 255, 0, 219, 182, 146, 109, 73, 36 }, { 0, 255, 51, 102, 153, 204, 0, 255 } };
		const uint8_t color[4][3] = { { 0, 0, 255 }, { 255, 255, 255 }, { 85, 85, 255 }, { 170, 170, 255 } };
		Bytes wanted;
		for(int i = 0; i < 16; ++i)
		{
			wanted.insert(wanted.end(), color[i & 3], color[i & 3] + 3);
			wanted.push_back(alpha[order][i & 7]);
		}
		one_block(context, order ? "BC3, six alpha steps" : "BC3, eight alpha steps", KVGPU_FORMAT_BC3, block, wanted);
	}
}

// Every level has its own color; a quad of a level's size must show it.
void mip_levels(Context& context)
{
	for(int format : { KVGPU_FORMAT_RGBA8, KVGPU_FORMAT_BC1, KVGPU_FORMAT_BC2, KVGPU_FORMAT_BC3 })
	{
		TextureDesc desc;
		desc.format = format;
		desc.width = 64;
		desc.height = 32;
		desc.levels = 7;
		std::vector<Bytes> data(7);
		const void* levels[7];
		for(int l = 0; l < 7; ++l)
		{
			// 5 bit red and blue values that all formats hold exactly.
			const int red = 4 * l + 3, blue = 31 - 4 * l;
			data[l].resize(level_bytes(desc, l));
			if(format == KVGPU_FORMAT_RGBA8)
				for(size_t i = 0; i < data[l].size(); i += 4)
				{
					data[l][i] = static_cast<uint8_t>(red << 3 | red >> 2);
					data[l][i + 2] = static_cast<uint8_t>(blue << 3 | blue >> 2);
					data[l][i + 3] = 255;
				}
			else
				for(size_t i = 0, size = format == KVGPU_FORMAT_BC1 ? 8 : 16; i < data[l].size(); i += size)
				{
					if(size == 16) memset(&data[l][i], format == KVGPU_FORMAT_BC2 ? 255 : 0, 8);
					if(format == KVGPU_FORMAT_BC3) data[l][i] = data[l][i + 1] = 255;
					data[l][i + size - 8] = static_cast<uint8_t>(blue);
					data[l][i + size - 7] = static_cast<uint8_t>(red << 3);
				}
			levels[l] = &data[l][0];
		}
		Texture* t = context.create_texture(desc, levels);
		bool good = t != nullptr;
		for(int l = 0; l < 7 && good; ++l)
		{
			const int w = std::max(1, 64 >> l), h = std::max(1, 32 >> l), red = 4 * l + 3, blue = 31 - 4 * l;
			const Bytes got = draw_quad(context, t, w, h, kWhole, false, true);
			for(size_t i = 0; i < got.size(); i += 4)
				good = good && got[i] == (red << 3 | red >> 2) && got[i + 1] == 0 && got[i + 2] == (blue << 3 | blue >> 2) && got[i + 3] == 255;
			if(!good) printf("  FAILED mip level %d of format %d\n", l, format);
		}
		if(good) printf("  mip levels of format %d: 7 levels as expected\n", format);
		else ++failures;
		context.destroy_texture(t);
	}
}

// Draws every face through the directions the OpenGL specification gives for
// its corners. All 6 * 16 texels differ.
void cube_faces(Context& context)
{
	TextureDesc desc;
	desc.format = KVGPU_FORMAT_RGBA8;
	desc.width = desc.height = 4;
	desc.cube = true;
	std::vector<Bytes> face(6, Bytes(64));
	const void* levels[6];
	for(int f = 0; f < 6; ++f)
	{
		for(int i = 0; i < 16; ++i)
		{
			face[f][i * 4] = static_cast<uint8_t>(f * 40);
			face[f][i * 4 + 1] = static_cast<uint8_t>((i & 3) * 60);
			face[f][i * 4 + 2] = static_cast<uint8_t>((i >> 2) * 60);
			face[f][i * 4 + 3] = 255;
		}
		levels[f] = &face[f][0];
	}
	Texture* t = context.create_texture(desc, levels);
	const float st[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	const char* names[6] = { "cube face +x", "cube face -x", "cube face +y", "cube face -y", "cube face +z", "cube face -z" };
	for(int f = 0; f < 6; ++f)
	{
		float corner[4][3];
		for(int i = 0; i < 4; ++i)
		{
			const float s = st[i][0], v = st[i][1];
			const float d[6][3] = { { 1, -v, -s }, { -1, -v, s }, { s, 1, v }, { s, -1, -v }, { s, -v, 1 }, { -s, -v, -1 } };
			memcpy(corner[i], d[f], 12);
		}
		expect(names[f], draw_quad(context, t, 4, 4, corner, true, false), face[f]);
	}
	context.destroy_texture(t);
}

// The interface is replayed for four tiles. Drawing the same list into one
// tile lying across the seams must give the same pixels.
void tiles(const std::string& name)
{
	const int width = 1280, height = 720;
	std::unique_ptr<Backend> backend = create_backend(name, 64u << 20);
	std::vector<uint32_t> picture, commands;
	if(!render_scene(*backend, kSceneCount - 1, width, height, picture, &commands)) { printf("  FAILED: %s\n", backend->error().c_str()); ++failures; return; }
	uint32_t call[2] = {};
	int calls = 0;
	std::vector<uint32_t> between;
	for(size_t i = 0; i < commands.size();)
	{
		const uint32_t op = commands[i] >> 24;
		size_t length = 1;
		if(op == KVGPU_PKT_SET >> 24) length += commands[i] & KVGPU_PKT_SET_COUNT_MASK;
		else if(op == KVGPU_PKT_LUT >> 24) length += commands[i] & KVGPU_PKT_SET_COUNT_MASK;
		else if(op == KVGPU_PKT_CALL >> 24) { length = 2; call[0] = commands[i]; call[1] = commands[i + 1]; ++calls; }
		// Between two replays only the tile, its plane and STORE may appear.
		if(calls > 0 && op == KVGPU_PKT_SET >> 24)
		{
			const uint32_t first = (commands[i] >> KVGPU_PKT_SET_START_SHIFT) & KVGPU_PKT_SET_START_MASK;
			if(first != KVGPU_ST_TILE_POS && first != KVGPU_ST_COLOR_BASE) { printf("  FAILED: state %u changes between tiles\n", first); ++failures; }
		}
		i += length;
	}
	if(calls != 4) { printf("  FAILED: %d replays instead of 4\n", calls); ++failures; return; }
	size_t compared = 0, different = 0;
	Buffer plane;
	backend->allocate(640 * 360 * 4, plane, true);
	for(int y : { 0, 100, 180, 356, 360 })
		for(int x : { 0, 8, 320, 632, 640 })
		{
			const uint32_t list[] = { KVGPU_PKT_INVALIDATE,
				KVGPU_PKT_SET | KVGPU_ST_TILE_POS << KVGPU_PKT_SET_START_SHIFT | 2u, static_cast<uint32_t>(x) | static_cast<uint32_t>(y) << 16, 640u | 360u << 16,
				KVGPU_PKT_SET | KVGPU_ST_COLOR_BASE << KVGPU_PKT_SET_START_SHIFT | 2u, static_cast<uint32_t>(plane.gpu >> 6), 640u * 4,
				call[0], call[1], KVGPU_PKT_STORE | 1u << KVGPU_PKT_STORE_COLOR_SHIFT | 1u << KVGPU_PKT_STORE_LINEAR_SHIFT };
			const uint32_t fence = backend->submit(list, sizeof(list) / 4);
			if(!fence || !backend->wait(fence)) { printf("  FAILED: %s\n", backend->error().c_str()); ++failures; return; }
			backend->begin_read(plane, 0, plane.size);
			for(int row = 0; row < 360; ++row)
				for(int column = 0; column < 640; ++column)
				{
					uint32_t p;
					memcpy(&p, plane.cpu + (row * 640 + column) * 4, 4);
					different += p != picture[static_cast<size_t>(y + row) * width + x + column];
					++compared;
				}
		}
	backend->release(plane);
	printf("  %stiles at 25 places against the 2x2 tiled picture: %zu pixels, %zu differ\n", different ? "FAILED " : "", compared, different);
	failures += different != 0;
}

// A picture that covers only a corner is black elsewhere, in every tile.
void uncovered_display(Context& context)
{
	Vertex v[3] = {};
	const float place[3][2] = { { -1, 1 }, { -0.5f, 1 }, { -1, 0.5f } };
	for(int i = 0; i < 3; ++i)
	{
		v[i].position[0] = place[i][0];
		v[i].position[1] = place[i][1];
		v[i].position[3] = 1;
		for(float& c : v[i].color) c = 1;
	}
	const uint16_t indices[3] = { 0, 1, 2 };
	size_t white = 0, black = 0;
	for(int frame = 0; frame < 3; ++frame)
	{
		Draw d;
		d.mode = KVGPU_MODE_COPY;
		d.viewport = d.scissor = Rect{ 0, 0, context.width(), context.height() };
		context.set_target(nullptr);
		d.vertices = context.stream(v, sizeof(v));
		d.indices = context.stream(indices, sizeof(indices));
		d.vertex_count = d.index_count = 3;
		context.draw(d);
		context.present();
		const uint8_t* pixels = context.displayed_pixels();
		white = black = 0;
		for(size_t i = 0; i < context.displayed().size; i += 4) (pixels[i] == 255 ? white : black) += pixels[i + 1] == pixels[i];
	}
	const size_t all = static_cast<size_t>(context.width()) * context.height();
	const bool good = white + black == all && white > all / 40 && white < all / 25;
	printf("  %sdisplay with one triangle: %zu white pixels, %zu black\n", good ? "" : "FAILED ", white, black);
	failures += !good;
}

} // namespace

int main(int argc, char** argv)
{
	std::vector<std::string> names(argv + 1, argv + argc);
	if(names.empty()) names = { "model", "ref" };
	for(const std::string& name : names)
	{
		printf("%s\n", name.c_str());
		std::unique_ptr<Backend> backend = create_backend(name, 64u << 20);
		if(!backend) { printf("  not available\n"); return 1; }
		{
			Context context(*backend, 640, 360);
			formats(context);
			mip_levels(context);
			cube_faces(context);
			Context large(*backend, 1280, 720);
			uncovered_display(large);
		}
		if(!backend->error().empty()) { printf("  FAILED: %s\n", backend->error().c_str()); ++failures; }
		backend.reset();
		tiles(name);
	}
	return failures != 0;
}
