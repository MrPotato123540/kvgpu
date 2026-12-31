// SPDX-License-Identifier: Apache-2.0
// The software models behind the interface of the hardware.
#include <map>

#include "../model/gpu.h"
#include "kvgpu.h"
#ifdef KVGPU_WITH_VERILATOR
#include "../tb/rtl_gpu.h"
#endif

namespace kvgpu {

namespace {

const uint64_t kMemoryBase = 0x800000000ull; // the board's upper DDR4 range
const size_t kPage = 4096, kRingWords = 1u << 20;

// First fit over whole pages.
class PageAllocator
{
public:
	explicit PageAllocator(size_t bytes) { free_[0] = bytes / kPage * kPage; }
	bool take(size_t bytes, size_t& offset)
	{
		bytes = (bytes + kPage - 1) / kPage * kPage;
		if(bytes == 0) bytes = kPage;
		for(auto i = free_.begin(); i != free_.end(); ++i)
		{
			if(i->second < bytes) continue;
			offset = i->first;
			const size_t rest = i->second - bytes;
			free_.erase(i);
			if(rest) free_[offset + bytes] = rest;
			used_[offset] = bytes;
			return true;
		}
		return false;
	}
	void give(size_t offset)
	{
		const auto u = used_.find(offset);
		if(u == used_.end()) return;
		size_t bytes = u->second;
		used_.erase(u);
		auto next = free_.lower_bound(offset);
		if(next != free_.end() && next->first == offset + bytes) { bytes += next->second; next = free_.erase(next); }
		if(next != free_.begin())
		{
			auto before = next;
			--before;
			if(before->first + before->second == offset) { before->second += bytes; return; }
		}
		free_[offset] = bytes;
	}

private:
	std::map<size_t, size_t> free_, used_;
};

class ModelBackend : public Backend
{
public:
	ModelBackend(std::unique_ptr<kv::Gpu> (*make)(kv::Memory&), size_t bytes) : memory_(kMemoryBase, bytes), pages_(bytes), gpu_(make(memory_))
	{
		allocate(kRingWords * 4, ring_);
		gpu_->write_reg(KVGPU_REG_RING_BASE, static_cast<uint32_t>(ring_.gpu >> 6));
		gpu_->write_reg(KVGPU_REG_RING_SIZE, kRingWords);
		gpu_->write_reg(KVGPU_REG_CTRL, 1);
	}
	bool allocate(size_t bytes, Buffer& out, bool = false) override
	{
		size_t offset;
		if(!pages_.take(bytes, offset)) return false;
		out.cpu = memory_.data.get() + offset;
		out.gpu = kMemoryBase + offset;
		out.size = bytes;
		out.handle = static_cast<uint32_t>(offset / kPage + 1);
		return true;
	}
	void release(const Buffer& buffer) override { if(buffer.cpu) pages_.give(buffer.gpu - kMemoryBase); }
	uint32_t submit(const uint32_t* words, size_t count) override
	{
		if(count + 2 >= kRingWords) return 0;
		auto put = [this](uint32_t v) {
			memory_.write(ring_.gpu + tail_ * 4u, &v, 4);
			tail_ = (tail_ + 1) % kRingWords;
		};
		for(size_t i = 0; i < count; ++i) put(words[i]);
		put(KVGPU_PKT_FENCE);
		put(++fence_);
		gpu_->write_reg(KVGPU_REG_RING_TAIL, tail_);
		return gpu_->read_reg(KVGPU_REG_FENCE) == fence_ ? fence_ : 0;
	}
	bool wait(uint32_t fence) override { return static_cast<int32_t>(gpu_->read_reg(KVGPU_REG_FENCE) - fence) >= 0; }
	uint32_t read_register(uint32_t offset) override { return gpu_->read_reg(offset); }
	void clear_counters() override { gpu_->write_reg(KVGPU_REG_PERF_CTRL, 1); }
	std::string error() const override
	{
		const uint32_t code = gpu_->read_reg(KVGPU_REG_ERROR_CODE);
		return code ? "GPU error " + std::to_string(code) + ", info " + std::to_string(gpu_->read_reg(KVGPU_REG_ERROR_INFO)) : std::string();
	}

private:
	kv::FlatMemory memory_;
	PageAllocator pages_;
	std::unique_ptr<kv::Gpu> gpu_;
	Buffer ring_;
	uint32_t tail_ = 0, fence_ = 0;
};

// Accepts everything and draws nothing, to measure the CPU's part alone.
class DryBackend : public ModelBackend
{
public:
	explicit DryBackend(size_t bytes) : ModelBackend(kv::make_kv_gpu, bytes) {}
	uint32_t submit(const uint32_t*, size_t) override { return fence_ = fence_ + 1 ? fence_ + 1 : 1; }
	bool wait(uint32_t) override { return true; }

private:
	uint32_t fence_ = 0;
};

} // namespace

#ifdef KVGPU_WITH_DRM
std::unique_ptr<Backend> create_drm_backend(); // backend_drm.cpp
#endif

std::unique_ptr<Backend> create_backend(const std::string& name, size_t memory_bytes)
{
	if(name == "model") return std::unique_ptr<Backend>(new ModelBackend(kv::make_kv_gpu, memory_bytes));
	if(name == "ref") return std::unique_ptr<Backend>(new ModelBackend(kv::make_ref_gpu, memory_bytes));
	if(name == "dry") return std::unique_ptr<Backend>(new DryBackend(memory_bytes));
#ifdef KVGPU_WITH_VERILATOR
	if(name == "verilator") return std::unique_ptr<Backend>(new ModelBackend(kv::make_rtl_gpu, memory_bytes));
#endif
#ifdef KVGPU_WITH_DRM
	if(name == "drm") return create_drm_backend();
#endif
	return nullptr;
}

} // namespace kvgpu
