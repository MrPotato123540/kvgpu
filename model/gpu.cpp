// SPDX-License-Identifier: Apache-2.0
#include "gpu.h"

#include <algorithm>
#include <cstring>

namespace kv {

bool FlatMemory::read(uint64_t addr, void* out, size_t bytes)
{
	if(addr < base || addr - base > size || bytes > size - (addr - base)) return false;
	memcpy(out, data.get() + (addr - base), bytes);
	return true;
}
bool FlatMemory::write(uint64_t addr, const void* in, size_t bytes)
{
	if(addr < base || addr - base > size || bytes > size - (addr - base)) return false;
	memcpy(data.get() + (addr - base), in, bytes);
	return true;
}

Rect State::tile() const
{
	const int x = KV_FIELD(w[KVGPU_ST_TILE_POS], KVGPU_TILE_POS_X), y = KV_FIELD(w[KVGPU_ST_TILE_POS], KVGPU_TILE_POS_Y);
	return Rect{ x, y, x + static_cast<int>(KV_FIELD(w[KVGPU_ST_TILE_SIZE], KVGPU_TILE_SIZE_W)),
		y + static_cast<int>(KV_FIELD(w[KVGPU_ST_TILE_SIZE], KVGPU_TILE_SIZE_H)) };
}
Rect State::clip() const
{
	const Rect t = tile();
	const uint32_t lo = w[KVGPU_ST_SCISSOR_MIN], hi = w[KVGPU_ST_SCISSOR_MAX];
	return Rect{ std::max<int>(t.x0, KV_FIELD(lo, KVGPU_SCISSOR_MIN_X)), std::max<int>(t.y0, KV_FIELD(lo, KVGPU_SCISSOR_MIN_Y)),
		std::min<int>(t.x1, KV_FIELD(hi, KVGPU_SCISSOR_MAX_X)), std::min<int>(t.y1, KV_FIELD(hi, KVGPU_SCISSOR_MAX_Y)) };
}
bool State::valid_target() const
{
	const Rect t = tile();
	const int width = t.x1 - t.x0, height = t.y1 - t.y0;
	return width >= 8 && width <= 640 && width % 8 == 0 && height >= 4 && height <= 360 && height % 4 == 0 && t.x0 % 8 == 0;
}
bool State::valid_draw() const
{
	const uint32_t raster = w[KVGPU_ST_RASTER], shade = w[KVGPU_ST_SHADE], count = w[KVGPU_ST_VERTEX_COUNT];
	if(!valid_target() || count == 0 || count > 65536 || KV_FIELD(raster, KVGPU_RASTER_CULL) == 3 ||
		KV_FIELD(raster, KVGPU_RASTER_BLEND) > KVGPU_BLEND_PREMUL || KV_FIELD(shade, KVGPU_SHADE_MIX) > KVGPU_MIX_SCALE_ALL)
		return false;
	for(int unit = 0; unit < 2; ++unit)
	{
		if(!((shade >> (KVGPU_SHADE_TEX0_SHIFT + unit)) & 1)) continue;
		const uint32_t size = w[unit ? KVGPU_ST_TEX1_SIZE : KVGPU_ST_TEX0_SIZE];
		const uint32_t largest = std::max(KV_FIELD(size, KVGPU_TEX0_SIZE_W), KV_FIELD(size, KVGPU_TEX0_SIZE_H)) + 1;
		const uint32_t levels = KV_FIELD(size, KVGPU_TEX0_SIZE_LEVELS) + 1;
		if(levels > 12 || (largest >> (levels - 1)) == 0) return false;
	}
	return true;
}

Gpu::Gpu(Memory& memory) : color(kWidth * kHeight), depth(kWidth * kHeight), state(), counters(), memory(memory),
	enable(0), irq_status(0), irq_enable(0), ring_base(0), ring_size(0), head(0), tail(0), fence(0), error_code(0),
	error_info(0), timeout(0x0BEBC200)
{
}

void Gpu::fail(uint32_t code, uint32_t info)
{
	if(error_code != KVGPU_ERR_NONE) return;
	error_code = code;
	error_info = info;
	irq_status |= 1u << KVGPU_IRQ_STATUS_ERROR_SHIFT;
}

uint32_t Gpu::read_reg(uint32_t offset) const
{
	switch(offset)
	{
	case KVGPU_REG_ID: return 0x4B564750;
	case KVGPU_REG_VERSION: return KVGPU_INTERFACE_VERSION;
	case KVGPU_REG_CAPS: return kWidth | (kHeight << KVGPU_CAPS_HEIGHT_SHIFT);
	case KVGPU_REG_CTRL: return enable;
	case KVGPU_REG_STATUS: return error_code ? 1u << KVGPU_STATUS_ERROR_SHIFT : 0;
	case KVGPU_REG_IRQ_STATUS: return irq_status;
	case KVGPU_REG_IRQ_ENABLE: return irq_enable;
	case KVGPU_REG_RING_BASE: return ring_base;
	case KVGPU_REG_RING_SIZE: return ring_size;
	case KVGPU_REG_RING_HEAD: return head;
	case KVGPU_REG_RING_TAIL: return tail;
	case KVGPU_REG_FENCE: return fence;
	case KVGPU_REG_ERROR_CODE: return error_code;
	case KVGPU_REG_ERROR_INFO: return error_info;
	case KVGPU_REG_TIMEOUT: return timeout;
	case KVGPU_REG_PERF_VERTICES: return static_cast<uint32_t>(counters.vertices);
	case KVGPU_REG_PERF_TRI_IN: return static_cast<uint32_t>(counters.triangles_in);
	case KVGPU_REG_PERF_TRI_SETUP: return static_cast<uint32_t>(counters.triangles_setup);
	case KVGPU_REG_PERF_FRAGMENTS: return static_cast<uint32_t>(counters.fragments);
	case KVGPU_REG_PERF_SHADED: return static_cast<uint32_t>(counters.shaded);
	case KVGPU_REG_PERF_WRITTEN: return static_cast<uint32_t>(counters.written);
	case KVGPU_REG_PERF_TEXELS: return static_cast<uint32_t>(counters.texels);
	default: return 0;
	}
}

void Gpu::write_reg(uint32_t offset, uint32_t value)
{
	switch(offset)
	{
	case KVGPU_REG_CTRL:
		enable = value & 1;
		if((value >> KVGPU_CTRL_RESET_SHIFT) & 1) head = tail = error_code = error_info = irq_status = 0;
		break;
	case KVGPU_REG_IRQ_STATUS: irq_status &= ~value; break;
	case KVGPU_REG_IRQ_ENABLE: irq_enable = value; break;
	case KVGPU_REG_RING_BASE: ring_base = value; break;
	case KVGPU_REG_RING_SIZE: ring_size = value; break;
	case KVGPU_REG_RING_TAIL: tail = value; break;
	case KVGPU_REG_TIMEOUT: timeout = value; break;
	case KVGPU_REG_PERF_CTRL: if(value & 1) counters = Counters(); break;
	default: break;
	}
	if(enable) run_ring();
}

// A packet may wrap around the end of the ring.
void Gpu::run_ring()
{
	if(ring_size < 64 || ring_size > (1u << 20) || (ring_size & (ring_size - 1)) != 0) return;
	const uint32_t mask = ring_size - 1;
	std::vector<uint32_t> words;
	while(((tail - head) & mask) != 0 && error_code == 0)
	{
		const uint32_t available = (tail - head) & mask;
		words.resize(available);
		const uint64_t base = static_cast<uint64_t>(ring_base) << 6;
		const uint32_t first = std::min(available, ring_size - (head & mask));
		if(!memory.read(base + (head & mask) * 4u, &words[0], first * 4u) ||
			(first < available && !memory.read(base, &words[first], (available - first) * 4u)))
		{
			fail(KVGPU_ERR_BUS, ring_base);
			return;
		}
		for(uint32_t at = 0; at < available;)
		{
			const uint32_t used = execute(&words[at], available - at, false);
			if(used == 0) return;
			at += used;
			head = (head + used) & mask;
		}
	}
}

uint32_t Gpu::execute(const uint32_t* words, uint32_t available, bool in_list)
{
	const uint32_t header = words[0], op = header & 0xff000000u;
	uint32_t payload = 0;
	if(op == KVGPU_PKT_NOP || op == KVGPU_PKT_SET || op == KVGPU_PKT_LUT) payload = KV_FIELD(header, KVGPU_PKT_SET_COUNT);
	else if(op == KVGPU_PKT_FENCE || op == KVGPU_PKT_CALL) payload = 1;
	else if(op > KVGPU_PKT_CALL) { fail(KVGPU_ERR_OPCODE, header); return 0; }
	if(payload >= available) { fail(KVGPU_ERR_PACKET, header); return 0; }

	switch(op)
	{
	case KVGPU_PKT_SET:
	{
		const uint32_t start = KV_FIELD(header, KVGPU_PKT_SET_START);
		if(payload == 0 || start + payload > KVGPU_STATE_WORDS) { fail(KVGPU_ERR_PACKET, header); return 0; }
		memcpy(&state.w[start], words + 1, payload * 4u);
		break;
	}
	case KVGPU_PKT_LUT:
	{
		const uint32_t start = KV_FIELD(header, KVGPU_PKT_LUT_START), table = KV_FIELD(header, KVGPU_PKT_LUT_TABLE);
		if(payload == 0 || start + payload > (table == KVGPU_LUT_GAMMA ? 256u : 1024u))
		{ fail(KVGPU_ERR_PACKET, header); return 0; }
		memcpy(&state.lut[table][start], words + 1, payload * 4u);
		break;
	}
	case KVGPU_PKT_DRAW:
	{
		const uint32_t count = KV_FIELD(header, KVGPU_PKT_DRAW_COUNT);
		if(count % 3 != 0) { fail(KVGPU_ERR_PACKET, header); return 0; }
		if(!state.valid_draw()) { fail(KVGPU_ERR_STATE, header); return 0; }
		draw(count);
		break;
	}
	case KVGPU_PKT_CLEAR:
	case KVGPU_PKT_LOAD:
	case KVGPU_PKT_STORE:
		if(!state.valid_target()) { fail(KVGPU_ERR_STATE, header); return 0; }
		if(op == KVGPU_PKT_CLEAR) clear(header); else transfer(header, op == KVGPU_PKT_STORE);
		break;
	case KVGPU_PKT_INVALIDATE: invalidate(); break;
	case KVGPU_PKT_FENCE:
		fence = words[1];
		if(KV_FIELD(header, KVGPU_PKT_FENCE_IRQ)) irq_status |= 1u << KVGPU_IRQ_STATUS_FENCE_SHIFT;
		break;
	case KVGPU_PKT_CALL:
	{
		if(in_list) { fail(KVGPU_ERR_OPCODE, header); return 0; }
		std::vector<uint32_t> list(KV_FIELD(header, KVGPU_PKT_CALL_COUNT));
		if(!list.empty() && !memory.read(static_cast<uint64_t>(words[1]) << 6, &list[0], list.size() * 4u))
		{ fail(KVGPU_ERR_BUS, words[1]); return 0; }
		for(uint32_t at = 0; at < list.size();)
		{
			const uint32_t used = execute(&list[at], static_cast<uint32_t>(list.size()) - at, true);
			if(used == 0) return 0;
			at += used;
		}
		break;
	}
	default: break;
	}
	return error_code == 0 ? payload + 1 : 0;
}

void Gpu::clear(uint32_t header)
{
	const Rect t = state.tile(), c = state.clip();
	for(int y = c.y0; y < c.y1; ++y)
		for(int x = c.x0; x < c.x1; ++x)
		{
			if(KV_FIELD(header, KVGPU_PKT_CLEAR_COLOR)) color_at(x - t.x0, y - t.y0) = state.w[KVGPU_ST_CLEAR_COLOR];
			if(KV_FIELD(header, KVGPU_PKT_CLEAR_DEPTH)) depth_at(x - t.x0, y - t.y0) = state.w[KVGPU_ST_CLEAR_DEPTH] & 0xffffffu;
		}
}

static uint32_t swap_rb(uint32_t p) { return (p & 0xff00ff00u) | ((p >> 16) & 255) | ((p & 255) << 16); }

void Gpu::transfer(uint32_t header, bool store)
{
	const Rect t = state.tile();
	const int width = t.x1 - t.x0, height = t.y1 - t.y0;
	const bool linear = KV_FIELD(header, KVGPU_PKT_STORE_LINEAR) != 0;
	for(int plane = 0; plane < 2; ++plane)
	{
		if(!((header >> plane) & 1)) continue;
		const uint64_t base = state.address(plane ? KVGPU_ST_DEPTH_BASE : KVGPU_ST_COLOR_BASE);
		const uint64_t stride = state.w[plane ? KVGPU_ST_DEPTH_STRIDE : KVGPU_ST_COLOR_STRIDE] & ~63u;
		const bool swap = plane == 0 && KV_FIELD(header, KVGPU_PKT_STORE_SWAP_RB) != 0;
		for(int y = 0; y < height; ++y)
			for(int x = 0; x < width; x += 4)
			{
				// Four pixels are one bus word in both layouts.
				const uint64_t addr = linear ? base + y * stride + x * 4u : base + (y / 4) * stride + x * 16u + (y & 3) * 16u;
				uint32_t p[4];
				if(!store && !memory.read(addr, p, 16)) { fail(KVGPU_ERR_BUS, static_cast<uint32_t>(addr >> 6)); return; }
				for(int i = 0; i < 4; ++i)
				{
					uint32_t& cell = plane ? depth_at(x + i, y) : color_at(x + i, y);
					if(store) p[i] = swap ? swap_rb(cell) : cell;
					else cell = plane ? p[i] & 0xffffffu : swap ? swap_rb(p[i]) : p[i];
				}
				if(store && !memory.write(addr, p, 16)) { fail(KVGPU_ERR_BUS, static_cast<uint32_t>(addr >> 6)); return; }
			}
	}
}

} // namespace kv
