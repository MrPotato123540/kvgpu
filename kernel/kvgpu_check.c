// SPDX-License-Identifier: GPL-2.0-only
/*
 * Command list validation.
 *
 * The GPU works with bus addresses, so nothing but this file keeps a client
 * from reading or overwriting the memory of others. Every address the GPU can
 * derive from the state words must lie in one buffer of the client. Vertex
 * indices are not read here: the GPU compares them with VERTEX_COUNT itself.
 */
#ifdef __KERNEL__
#include <linux/minmax.h>
#include <linux/string.h>
#else
#include <string.h>
#define max(a, b) ((a) > (b) ? (a) : (b))
#endif
#include "kvgpu_check.h"

#define FIELD(value, name) (((value) >> name##_SHIFT) & name##_MASK)
#define OPCODE(header) ((header) & 0xff000000u)
#define VERTEX_BYTES 72

/* Payload words of a packet, -1 for an unknown one. */
static int payload_of(u32 header)
{
	switch (OPCODE(header)) {
	case KVGPU_PKT_NOP:
	case KVGPU_PKT_SET:
	case KVGPU_PKT_LUT:
		return FIELD(header, KVGPU_PKT_SET_COUNT);
	case KVGPU_PKT_CALL:
		return 1;
	case KVGPU_PKT_DRAW:
	case KVGPU_PKT_CLEAR:
	case KVGPU_PKT_LOAD:
	case KVGPU_PKT_STORE:
	case KVGPU_PKT_INVALIDATE:
		return 0;
	default:	/* also FENCE: fences belong to the driver */
		return -1;
	}
}

u64 kvgpu_check_size(const u32 *words, u32 count)
{
	u64 size = 0;
	u32 at = 0;

	while (at < count) {
		const int payload = payload_of(words[at]);

		if (payload < 0 || (u32)payload >= count - at)
			return 0;
		if (OPCODE(words[at]) == KVGPU_PKT_CALL)
			size += FIELD(words[at], KVGPU_PKT_CALL_COUNT);
		else
			size += payload + 1;
		at += payload + 1;
	}
	return size;
}

static bool target_ok(const struct kvgpu_check *c)
{
	const u32 pos = c->state->word[KVGPU_ST_TILE_POS];
	const u32 size = c->state->word[KVGPU_ST_TILE_SIZE];
	const u32 w = FIELD(size, KVGPU_TILE_SIZE_W);
	const u32 h = FIELD(size, KVGPU_TILE_SIZE_H);

	return w >= 8 && w <= 640 && w % 8 == 0 && h >= 4 && h <= 360 && h % 4 == 0 &&
	       FIELD(pos, KVGPU_TILE_POS_X) % 8 == 0;
}

static bool transfer_ok(const struct kvgpu_check *c, u32 header, bool store)
{
	const u32 *s = c->state->word;
	const u64 w = FIELD(s[KVGPU_ST_TILE_SIZE], KVGPU_TILE_SIZE_W);
	const u64 h = FIELD(s[KVGPU_ST_TILE_SIZE], KVGPU_TILE_SIZE_H);
	const bool linear = FIELD(header, KVGPU_PKT_STORE_LINEAR);
	const u64 rows = linear ? h : h / 4;
	const u64 row = linear ? w * 4 : w * 16;
	int plane;

	if (!target_ok(c))
		return false;
	for (plane = 0; plane < 2; plane++) {
		const u64 start = (u64)s[plane ? KVGPU_ST_DEPTH_BASE : KVGPU_ST_COLOR_BASE] << 6;
		const u64 stride = s[plane ? KVGPU_ST_DEPTH_STRIDE : KVGPU_ST_COLOR_STRIDE] & ~63u;

		if ((header >> plane) & 1 &&
		    !c->range(c->data, start, start + (rows - 1) * stride + row, store))
			return false;
	}
	return true;
}

/* All levels and faces of a texture, whatever level a pixel will select. */
static bool texture_ok(const struct kvgpu_check *c, int unit)
{
	const u32 *s = c->state->word + (unit ? KVGPU_ST_TEX1_BASE - KVGPU_ST_TEX0_BASE : 0);
	const u32 size = s[KVGPU_ST_TEX0_SIZE], mode = s[KVGPU_ST_TEX0_MODE];
	const u32 format = FIELD(mode, KVGPU_TEX0_MODE_FORMAT);
	const u32 w = FIELD(size, KVGPU_TEX0_SIZE_W) + 1, h = FIELD(size, KVGPU_TEX0_SIZE_H) + 1;
	const u32 levels = FIELD(size, KVGPU_TEX0_SIZE_LEVELS) + 1;
	const u32 block = format == KVGPU_FORMAT_RGBA8 ? 64 : format == KVGPU_FORMAT_BC1 ? 8 : 16;
	const u64 base = (u64)s[KVGPU_ST_TEX0_BASE] << 6;
	u64 first = ~0ull, last = 0;
	u32 i;

	if (levels > 12 || (max(w, h) >> (levels - 1)) == 0)
		return false;
	for (i = 0; i < levels; i++) {
		const u64 blocks = (u64)((max(w >> i, 1u) + 3) / 4) * ((max(h >> i, 1u) + 3) / 4);
		const u64 start = (u64)(s[KVGPU_ST_TEX0_LEVEL + i] & 0xffffff) << 6;

		if (start < first)
			first = start;
		last = max(last, start + blocks * block);
	}
	if (!unit && FIELD(mode, KVGPU_TEX0_MODE_CUBE))
		last += 5 * ((u64)(s[KVGPU_ST_TEX0_FACE] & 0xffffff) << 6);
	return c->range(c->data, base + first, base + last, false);
}

static bool draw_ok(const struct kvgpu_check *c, u32 header)
{
	const u32 *s = c->state->word;
	const u64 indices = FIELD(header, KVGPU_PKT_DRAW_COUNT), vertices = s[KVGPU_ST_VERTEX_COUNT];
	const u64 vertex = (u64)s[KVGPU_ST_VERTEX_BASE] << 6, index = (u64)s[KVGPU_ST_INDEX_BASE] << 6;
	const u32 raster = s[KVGPU_ST_RASTER], shade = s[KVGPU_ST_SHADE];

	if (indices % 3 || !target_ok(c) || !vertices || vertices > 65536 ||
	    FIELD(raster, KVGPU_RASTER_CULL) == 3 || FIELD(raster, KVGPU_RASTER_BLEND) > KVGPU_BLEND_PREMUL ||
	    FIELD(shade, KVGPU_SHADE_MIX) > KVGPU_MIX_SCALE_ALL)
		return false;
	if (FIELD(shade, KVGPU_SHADE_TEX0) && !texture_ok(c, 0))
		return false;
	if (FIELD(shade, KVGPU_SHADE_TEX1) && !texture_ok(c, 1))
		return false;
	return !indices || (c->range(c->data, index, index + indices * 2, false) &&
			    c->range(c->data, vertex, vertex + vertices * VERTEX_BYTES, false));
}

/* One packet that already stands in the output. */
static bool packet_ok(struct kvgpu_check *c, const u32 *packet, u32 payload)
{
	const u32 header = packet[0];

	switch (OPCODE(header)) {
	case KVGPU_PKT_SET: {
		const u32 start = FIELD(header, KVGPU_PKT_SET_START);

		if (!payload || start + payload > KVGPU_STATE_WORDS)
			return false;
		memcpy(&c->state->word[start], packet + 1, payload * 4);
		return true;
	}
	case KVGPU_PKT_LUT: {
		const u32 start = FIELD(header, KVGPU_PKT_LUT_START), table = FIELD(header, KVGPU_PKT_LUT_TABLE);

		if (!payload || start + payload > (table == KVGPU_LUT_GAMMA ? 256 : 1024))
			return false;
		memcpy(&c->state->lut[table][start], packet + 1, payload * 4);
		return true;
	}
	case KVGPU_PKT_DRAW:
		return draw_ok(c, header);
	case KVGPU_PKT_CLEAR:
		return target_ok(c);
	case KVGPU_PKT_LOAD:
	case KVGPU_PKT_STORE:
		return transfer_ok(c, header, OPCODE(header) == KVGPU_PKT_STORE);
	case KVGPU_PKT_NOP:
	case KVGPU_PKT_INVALIDATE:
		return true;
	default:
		return false;
	}
}

static bool list_ok(struct kvgpu_check *c, u32 start, u32 end)
{
	while (start < end) {
		const int payload = payload_of(c->out[start]);

		if (payload < 0 || (u32)payload >= end - start || !packet_ok(c, c->out + start, payload))
			return false;
		start += payload + 1;
	}
	return true;
}

/*
 * Looks only at the copies in c->out: the buffers can still be written by
 * other threads of the client.
 */
bool kvgpu_check(struct kvgpu_check *c, const u32 *words, u32 count)
{
	c->used = 0;
	c->at = 0;
	while (c->at < count) {
		const u32 header = words[c->at], start = c->used;
		const int payload = payload_of(header);

		if (payload < 0 || (u32)payload >= count - c->at)
			return false;
		if (OPCODE(header) == KVGPU_PKT_CALL) {
			const u32 length = FIELD(header, KVGPU_PKT_CALL_COUNT);

			if (length > c->room - c->used)
				return false;
			if (length && !c->fetch(c->data, (u64)words[c->at + 1] << 6, c->out + start, length))
				return false;
			c->used += length;
		} else {
			if ((u32)payload + 1 > c->room - c->used)
				return false;
			memcpy(c->out + start, words + c->at, (payload + 1) * 4);
			c->used += payload + 1;
		}
		if (!list_ok(c, start, c->used))
			return false;
		c->at += payload + 1;
	}
	return true;
}
