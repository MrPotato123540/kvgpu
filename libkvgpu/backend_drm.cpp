// SPDX-License-Identifier: Apache-2.0
// The board: command lists go to the kernel driver in kernel/.
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <unordered_map>

#include "../kernel/kvgpu_drm.h"
#include "kvgpu.h"
#include "kvgpu_regs.h"

namespace kvgpu {

namespace {

const uint32_t kId = 0x4b564750;

int call(int fd, unsigned long request, void* arguments)
{
	int r;
	do r = ioctl(fd, request, arguments); while(r == -1 && errno == EINTR);
	return r == -1 ? errno : 0;
}

class DrmBackend : public Backend
{
public:
	DrmBackend(int fd, const drm_kvgpu_info& info) : fd_(fd), info_(info) {}
	~DrmBackend() override
	{
		// Closing the file frees the buffers, the mappings are ours.
		for(auto& m : mappings_) munmap(m.second, sizes_[m.first]);
		close(fd_);
	}
	bool allocate(size_t bytes, Buffer& out, bool cpu_reads) override
	{
		drm_kvgpu_gem_create c = {};
		c.size = bytes;
		c.flags = cpu_reads ? KVGPU_GEM_CACHED : 0;
		if(call(fd_, DRM_IOCTL_KVGPU_GEM_CREATE, &c)) return false;
		void* cpu = mmap(nullptr, c.size, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, static_cast<off_t>(c.mmap_offset));
		if(cpu == MAP_FAILED) { drop(c.handle); return false; }
		out.cpu = static_cast<uint8_t*>(cpu);
		out.gpu = c.address;
		out.size = bytes;
		out.handle = c.handle;
		mappings_[c.handle] = cpu;
		sizes_[c.handle] = c.size;
		return true;
	}
	void release(const Buffer& buffer) override
	{
		const auto m = mappings_.find(buffer.handle);
		if(!buffer.cpu || m == mappings_.end()) return;
		munmap(m->second, sizes_[m->first]);
		sizes_.erase(m->first);
		mappings_.erase(m);
		drop(buffer.handle);
	}
	void begin_read(const Buffer& b, size_t offset, size_t bytes) override { sync(b, KVGPU_SYNC_READ, offset, bytes); }
	void end_write(const Buffer& b, size_t offset, size_t bytes) override { sync(b, KVGPU_SYNC_WRITE, offset, bytes); }
	uint32_t submit(const uint32_t* words, size_t count) override
	{
		// The state stays between submissions, so a list may be cut between
		// any two packets.
		uint32_t fence = 0;
		while(count)
		{
			const size_t part = cut(words, count);
			drm_kvgpu_submit s = {};
			s.words = reinterpret_cast<uintptr_t>(words);
			s.count = static_cast<uint32_t>(part);
			const int e = part ? call(fd_, DRM_IOCTL_KVGPU_SUBMIT, &s) : EINVAL;
			if(e)
			{
				char text[160];
				snprintf(text, sizeof(text), "the driver refused a command list: %s, packet 0x%08x at word %u", strerror(e),
					s.bad_word < part ? words[s.bad_word] : 0, s.bad_word);
				error_ = text;
				return 0;
			}
			fence = s.fence;
			words += part;
			count -= part;
		}
		return fence;
	}
	bool wait(uint32_t fence) override
	{
		drm_kvgpu_wait w = {};
		w.fence = fence;
		w.timeout_ns = 20ll * 1000000000;
		const int e = call(fd_, DRM_IOCTL_KVGPU_WAIT, &w);
		if(e == EIO && w.failed)
		{
			char text[120];
			snprintf(text, sizeof(text), "GPU error %u, info 0x%08x, job %u", w.error, w.info, w.failed);
			error_ = text;
			code_ = w.error;
			code_info_ = w.info;
		}
		else if(e) error_ = std::string("waiting for the GPU: ") + strerror(e);
		return e == 0;
	}
	int share(const Buffer& buffer) override
	{
		drm_prime_handle p = {};
		p.handle = buffer.handle;
		p.flags = DRM_CLOEXEC | DRM_RDWR;
		return call(fd_, DRM_IOCTL_PRIME_HANDLE_TO_FD, &p) ? -1 : p.fd;
	}
	uint32_t read_register(uint32_t offset) override
	{
		if(offset == KVGPU_REG_ID) return info_.id;
		if(offset == KVGPU_REG_VERSION) return info_.version;
		if(offset == KVGPU_REG_CAPS) return info_.caps;
		if(offset == KVGPU_REG_ERROR_CODE) return code_;
		if(offset == KVGPU_REG_ERROR_INFO) return code_info_;
		const uint32_t counter = (offset - KVGPU_REG_PERF_CYCLES) / 4;
		drm_kvgpu_counters c = {};
		if(offset < KVGPU_REG_PERF_CYCLES || counter >= KVGPU_COUNTERS || call(fd_, DRM_IOCTL_KVGPU_COUNTERS, &c)) return 0;
		return c.values[counter];
	}
	void read_counters(uint32_t* values) override
	{
		static_assert(kCounters == KVGPU_COUNTERS, "counters of library and driver");
		drm_kvgpu_counters c = {};
		call(fd_, DRM_IOCTL_KVGPU_COUNTERS, &c);
		memcpy(values, c.values, sizeof(c.values));
	}
	void clear_counters() override
	{
		drm_kvgpu_counters c = {};
		c.flags = KVGPU_COUNTERS_CLEAR;
		call(fd_, DRM_IOCTL_KVGPU_COUNTERS, &c);
	}
	std::string error() const override { return error_; }

private:
	void drop(uint32_t handle)
	{
		drm_gem_close c = {};
		c.handle = handle;
		call(fd_, DRM_IOCTL_GEM_CLOSE, &c);
	}
	void sync(const Buffer& b, uint32_t flags, size_t offset, size_t bytes)
	{
		drm_kvgpu_gem_sync s = {};
		s.handle = b.handle;
		s.flags = flags;
		s.offset = offset;
		s.size = bytes;
		const int e = call(fd_, DRM_IOCTL_KVGPU_GEM_SYNC, &s);
		if(e) error_ = std::string("cache of a buffer: ") + strerror(e);
	}
	// Words of whole packets that the driver takes at once, called lists included.
	size_t cut(const uint32_t* words, size_t count) const
	{
		size_t at = 0;
		uint64_t length = 0;
		while(at < count)
		{
			const uint32_t header = words[at], op = header & 0xff000000u;
			size_t payload = 0;
			uint64_t adds = 0;
			if(op == KVGPU_PKT_NOP || op == KVGPU_PKT_SET || op == KVGPU_PKT_LUT) payload = header & KVGPU_PKT_SET_COUNT_MASK;
			else if(op == KVGPU_PKT_CALL) { payload = 1; adds = header & KVGPU_PKT_CALL_COUNT_MASK; }
			if(op != KVGPU_PKT_CALL) adds = payload + 1;
			if(length + adds > info_.max_words || at + payload >= count) break;
			length += adds;
			at += payload + 1;
		}
		return at;
	}

	int fd_;
	drm_kvgpu_info info_;
	std::unordered_map<uint32_t, void*> mappings_;
	std::unordered_map<uint32_t, size_t> sizes_;
	std::string error_;
	uint32_t code_ = 0, code_info_ = 0;
};

} // namespace

std::unique_ptr<Backend> create_drm_backend()
{
	for(int minor = 128; minor < 192; ++minor)
	{
		char path[32];
		snprintf(path, sizeof(path), "/dev/dri/renderD%d", minor);
		const int fd = open(path, O_RDWR | O_CLOEXEC);
		if(fd < 0) continue;
		// Another driver may use the same number for something else.
		char name[16] = {};
		drm_version v = {};
		v.name = name;
		v.name_len = sizeof(name) - 1;
		drm_kvgpu_info info = {};
		if(!call(fd, DRM_IOCTL_VERSION, &v) && !strcmp(name, "kvgpu") && !call(fd, DRM_IOCTL_KVGPU_INFO, &info) &&
			info.id == kId && info.version == KVGPU_INTERFACE_VERSION)
			return std::unique_ptr<Backend>(new DrmBackend(fd, info));
		close(fd);
	}
	return nullptr;
}

} // namespace kvgpu
