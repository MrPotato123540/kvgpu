// SPDX-License-Identifier: Apache-2.0
// What the two software GPUs share: registers, command ring, packets, state
// and memory. RefGpu computes in double, KvGpu gives the hardware's exact bits.
#ifndef KVGPU_GPU_H
#define KVGPU_GPU_H

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>

#include "../spec/gen/kvgpu_regs.h"

namespace kv {

class Memory
{
public:
	virtual ~Memory() {}
	// Return false for an address without memory behind it.
	virtual bool read(uint64_t addr, void* data, size_t bytes) = 0;
	virtual bool write(uint64_t addr, const void* data, size_t bytes) = 0;
};

class FlatMemory : public Memory
{
public:
	FlatMemory(uint64_t base, size_t bytes) : base(base), size(bytes), data(static_cast<uint8_t*>(calloc(bytes, 1)), free) {}
	bool read(uint64_t addr, void* out, size_t bytes) override;
	bool write(uint64_t addr, const void* in, size_t bytes) override;
	uint64_t base;
	size_t size;
	std::unique_ptr<uint8_t, void (*)(void*)> data; // untouched pages cost nothing
};

#define KV_FIELD(value, name) (((value) >> name##_SHIFT) & name##_MASK)

struct Rect { int x0, y0, x1, y1; }; // x1, y1 not included

struct State
{
	uint32_t w[KVGPU_STATE_WORDS];
	uint32_t lut[4][1024];
	uint64_t address(int index) const { return static_cast<uint64_t>(w[index]) << 6; }
	Rect tile() const;         // screen position
	Rect clip() const;         // scissor inside the tile, screen position; may be empty
	bool valid_target() const; // tile usable
	bool valid_draw() const;
};

struct Counters
{
	uint64_t vertices, triangles_in, triangles_setup, fragments, shaded, written, texels;
};

class Gpu
{
public:
	explicit Gpu(Memory& memory);
	virtual ~Gpu() {}
	virtual uint32_t read_reg(uint32_t offset) const;
	virtual void write_reg(uint32_t offset, uint32_t value); // runs the ring to its end
	virtual bool irq() const { return (irq_status & irq_enable) != 0; }

	// Tile memory, one word per pixel: RGBA8, and 24-bit depth.
	std::vector<uint32_t> color, depth;
	State state;
	Counters counters;

protected:
	Memory& memory;
	void fail(uint32_t code, uint32_t info);
	uint32_t error() const { return error_code; }
	virtual void draw(uint32_t index_count) = 0;
	virtual void invalidate() {}
	uint32_t& color_at(int x, int y) { return color[y * kWidth + x]; } // inside the tile
	uint32_t& depth_at(int x, int y) { return depth[y * kWidth + x]; }
	static const int kWidth = 640, kHeight = 360;

private:
	void run_ring();
	// Executes one packet; returns the words it used, 0 after an error.
	uint32_t execute(const uint32_t* words, uint32_t available, bool in_list);
	void clear(uint32_t header);
	void transfer(uint32_t header, bool store);

	uint32_t enable, irq_status, irq_enable, ring_base, ring_size, head, tail, fence, error_code, error_info, timeout;
};

std::unique_ptr<Gpu> make_ref_gpu(Memory& memory);
std::unique_ptr<Gpu> make_kv_gpu(Memory& memory);

} // namespace kv
#endif
