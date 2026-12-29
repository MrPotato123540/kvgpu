// SPDX-License-Identifier: GPL-2.0-only
// Random command lists for kvgpu_check() and the exact model of the GPU: what
// the check accepts must not touch a byte outside the client's buffers, and
// must not end with an error other than a bad index.
//
// usage: check_fuzz [LISTS] [SEED]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

#include "../../model/gpu.h"
extern "C" {
#include "../kvgpu_check.h"
}

static const uint64_t kBase = 0x800000000ull, kPage = 4096;
struct Range { uint64_t start, end; };

// The whole memory is there; accesses outside the buffers are counted.
struct Watched : kv::Memory
{
	std::vector<uint8_t> data;
	std::vector<Range> ranges;
	Range ring{};
	long outside = 0;
	uint64_t worst = 0;
	explicit Watched(size_t bytes) : data(bytes) {}
	bool allowed(uint64_t a, size_t n) const
	{
		for(const Range& r : ranges) if(a >= r.start && a + n <= r.end) return true;
		return a >= ring.start && a + n <= ring.end;
	}
	bool touch(uint64_t a, size_t n)
	{
		if(!allowed(a, n)) { ++outside; worst = a; return false; }
		return true;
	}
	bool read(uint64_t a, void* out, size_t n) override { if(!touch(a, n)) return false; memcpy(out, &data[a - kBase], n); return true; }
	bool write(uint64_t a, const void* in, size_t n) override
	{ if(!touch(a, n) || (a < ring.end && a + n > ring.start)) return false; memcpy(&data[a - kBase], in, n); return true; }
};

static bool range(void* p, u64 start, u64 end, bool)
{
	for(const Range& r : static_cast<Watched*>(p)->ranges) if(start >= r.start && start <= end && end <= r.end) return true;
	return false;
}
static bool fetch(void* p, u64 address, u32* to, u32 words)
{
	Watched& w = *static_cast<Watched*>(p);
	if(!range(p, address, address + words * 4ull, false)) return false;
	memcpy(to, &w.data[address - kBase], words * 4ull);
	return true;
}

int main(int argc, char** argv)
{
	const long lists = argc > 1 ? atol(argv[1]) : 20000;
	std::mt19937 engine(argc > 2 ? static_cast<unsigned>(atol(argv[2])) : 1);
	auto random = [&]() -> uint32_t { return static_cast<uint32_t>(engine()); };
	auto number = [&](uint32_t lo, uint32_t hi) -> uint32_t { return lo + random() % (hi - lo + 1); };
	auto chance = [&](unsigned percent) { return random() % 100 < percent; };

	const size_t bytes = 4u << 20;
	const uint32_t ring = static_cast<uint32_t>((kBase + bytes) >> 6), ring_words = 1u << 16;
	Watched memory(bytes + ring_words * 4);
	memory.ring = Range{ kBase + bytes, kBase + bytes + ring_words * 4 };
	kvgpu_state state = {}, next;
	long accepted = 0, drawn = 0, index_errors = 0;
	std::unique_ptr<kv::Gpu> gpu;
	for(long n = 0; n < lists; ++n)
	{
		if(n % 500 == 0)
		{
			for(size_t i = 0; i < bytes; i += 4) { const uint32_t v = random(); memcpy(&memory.data[i], &v, 4); }
			// Small indices and sane positions, so that a lot is drawn.
			for(size_t i = 0; i < bytes / 2; i += 2) { const uint16_t v = static_cast<uint16_t>(random() % 40); memcpy(&memory.data[i], &v, 2); }
			for(size_t i = bytes / 2; i < bytes; i += 4) { const float v = static_cast<float>(random() % 2001) / 1000.0f - 1.0f; memcpy(&memory.data[i], &v, 4); }
			memory.ranges.clear();
			for(uint64_t at = kBase; at < kBase + bytes;)
			{
				const uint64_t size = kPage * number(1, chance(50) ? 8 : 128);
				if(chance(80)) memory.ranges.push_back(Range{ at, std::min(at + size, kBase + bytes) });
				at += size + (chance(50) ? kPage : 0);
			}
			gpu = kv::make_kv_gpu(memory);
			gpu->write_reg(KVGPU_REG_RING_BASE, ring);
			gpu->write_reg(KVGPU_REG_RING_SIZE, ring_words);
			state = kvgpu_state();
		}
		// An address, usually inside a buffer and sometimes close to its end.
		auto address = [&](uint32_t units) -> uint32_t {
			const Range& r = memory.ranges[random() % memory.ranges.size()];
			const uint32_t start = static_cast<uint32_t>(r.start >> 6), size = static_cast<uint32_t>((r.end - r.start) >> 6);
			if(chance(2)) return random();
			if(chance(15)) return start + size - number(0, std::min(units + 2, size));
			return start + number(0, size > units ? size - units : 0);
		};
		// Indices are in the lower half of the memory, positions in the upper.
		const uint32_t middle = static_cast<uint32_t>((kBase + bytes / 2) >> 6);
		auto address_in = [&](bool upper, uint32_t units) -> uint32_t {
			uint32_t a = address(units);
			for(int i = 0; i < 8 && (a >= middle) != upper; ++i) a = address(units);
			return a;
		};
		std::vector<u32> list;
		auto set = [&](uint32_t start, std::vector<uint32_t> v) {
			list.push_back(KVGPU_PKT_SET | start << KVGPU_PKT_SET_START_SHIFT | static_cast<uint32_t>(v.size()));
			list.insert(list.end(), v.begin(), v.end());
		};
		const uint32_t identity[16] = { 0x3f800000, 0, 0, 0, 0, 0x3f800000, 0, 0, 0, 0, 0x3f800000, 0, 0, 0, 0, 0x3f800000 };
		set(KVGPU_ST_MATRIX_CLIP, std::vector<uint32_t>(identity, identity + 16));
		for(uint32_t i = number(1, 5); i > 0; --i)
		{
			const uint32_t w = 8 * number(1, 6), h = 4 * number(1, 10);
			const bool linear = chance(30);
			set(KVGPU_ST_TILE_POS, { 0, w | h << 16, 0, w | h << 16 });
			set(KVGPU_ST_VIEWPORT, { 0x41a00000, 0x41a00000, 0x41a00000, 0x41a00000 });
			const uint32_t stride = 64 * number(linear ? (w + 15) / 16 : w / 4, 24), units = (linear ? h : h / 4) * stride / 64;
			set(KVGPU_ST_COLOR_BASE, { address(units), stride, address(units), stride | (chance(5) ? random() : 0) });
			set(KVGPU_ST_VERTEX_BASE, { address_in(true, 45), address_in(false, 4), chance(95) ? 40 : number(0, 70000) });
			set(KVGPU_ST_RASTER, { number(0, 2), random() & ~(4u << KVGPU_SHADE_MIX_SHIFT) });
			for(uint32_t unit = 0; unit < 2; ++unit)
			{
				const uint32_t tw = number(1, 64), th = number(1, 64), format = number(0, 3);
				uint32_t levels = 1;
				while(std::max(tw, th) >> levels && chance(70)) ++levels;
				std::vector<uint32_t> t = { address(300), (tw - 1) | (th - 1) << 12 | (levels - 1) << 24,
					format | static_cast<uint32_t>(random() & 0x3f1c) | (chance(20) ? 1u << KVGPU_TEX0_MODE_CUBE_SHIFT : 0), number(0, 40) };
				for(int l = 0; l < 12; ++l) t.push_back(chance(99) ? number(0, 60) : random());
				set(unit ? KVGPU_ST_TEX1_BASE : KVGPU_ST_TEX0_BASE, t);
			}
			list.push_back(KVGPU_PKT_CLEAR | 3);
			if(chance(40)) list.push_back(KVGPU_PKT_LOAD | number(0, 3) | (linear ? 4 : 0));
			if(chance(90)) list.push_back(KVGPU_PKT_DRAW | 3 * number(0, 20));
			list.push_back(KVGPU_PKT_STORE | number(0, 3) | (linear ? 4 : 0) | (chance(20) ? 8 : 0));
			if(chance(50)) list.push_back(KVGPU_PKT_INVALIDATE);
		}
		if(chance(20)) list[random() % list.size()] = random();
		if(chance(20)) list[random() % list.size()] ^= 1u << random() % 32;

		const u64 size = kvgpu_check_size(list.data(), static_cast<u32>(list.size()));
		if(!size || size > 60000) continue;
		std::vector<u32> out(size);
		next = state;
		struct kvgpu_check c = {};
		c.state = &next; c.data = &memory; c.range = range; c.fetch = fetch; c.out = out.data(); c.room = static_cast<u32>(size);
		if(!kvgpu_check(&c, list.data(), static_cast<u32>(list.size()))) continue;
		++accepted;
		state = next;
		memcpy(&memory.data[bytes], out.data(), c.used * 4);
		gpu->write_reg(KVGPU_REG_CTRL, 3);
		gpu->write_reg(KVGPU_REG_PERF_CTRL, 1);
		gpu->write_reg(KVGPU_REG_RING_TAIL, c.used);
		drawn += gpu->read_reg(KVGPU_REG_PERF_WRITTEN);
		const uint32_t code = gpu->read_reg(KVGPU_REG_ERROR_CODE);
		index_errors += code == KVGPU_ERR_INDEX;
		if(memory.outside || (code && code != KVGPU_ERR_INDEX))
		{
			printf("list %ld: error %u (0x%08x), %ld accesses outside, last at 0x%llx\n", n, code, gpu->read_reg(KVGPU_REG_ERROR_INFO),
				memory.outside, static_cast<unsigned long long>(memory.worst));
			return 1;
		}
	}
	printf("check: %ld lists, %ld accepted, %ld pixels drawn, %ld with a bad index, 0 accesses outside\n", lists, accepted, drawn, index_errors);
	return accepted == 0 || drawn == 0;
}
