// SPDX-License-Identifier: Apache-2.0
#include "screen.h"

#include <cerrno>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>
#include <vector>

#if __has_include(<drm/drm.h>)
#include <drm/drm.h>
#include <drm/drm_mode.h>
#else // Debian: package libdrm-dev
#include <libdrm/drm.h>
#include <libdrm/drm_mode.h>
#endif

namespace kvgpu {

namespace {

int call(int fd, unsigned long request, void* arguments)
{
	int r;
	do r = ioctl(fd, request, arguments); while(r == -1 && (errno == EINTR || errno == EAGAIN));
	return r == -1 ? errno : 0;
}
uint64_t pointer(const void* p) { return reinterpret_cast<uintptr_t>(p); }

// The kernel takes one change of the picture at a time. A thread hands over the
// next one as soon as the last has happened, so that neither the CPU nor the
// GPU has to wait for the monitor.
class KmsScreen : public Screen
{
public:
	KmsScreen(int fd, uint32_t format) : fd_(fd), format_(format), thread_([this] { run(); }) {}
	~KmsScreen() override
	{
		wait();
		{
			std::lock_guard<std::mutex> lock(mutex_);
			stop_ = true;
		}
		changed_.notify_all();
		thread_.join();
		drop();
		close(fd_); // gives the monitor back
	}

	// What is missing for a picture of this size.
	enum Missing { kNothing, kMode, kMonitor, kOutputs };
	Missing find(int width, int height)
	{
		drm_mode_card_res r = {};
		if(call(fd_, DRM_IOCTL_MODE_GETRESOURCES, &r) || !r.count_crtcs || !r.count_connectors) return kOutputs;
		// Monitors may come and go between the two calls; the lists only shrink here.
		std::vector<uint32_t> crtcs(r.count_crtcs), connectors(r.count_connectors);
		drm_mode_card_res full = {};
		full.crtc_id_ptr = pointer(crtcs.data());
		full.connector_id_ptr = pointer(connectors.data());
		full.count_crtcs = r.count_crtcs;
		full.count_connectors = r.count_connectors;
		if(call(fd_, DRM_IOCTL_MODE_GETRESOURCES, &full)) return kOutputs;
		Missing missing = kMonitor;
		for(uint32_t id : connectors)
		{
			drm_mode_get_connector c = {};
			c.connector_id = id;
			if(call(fd_, DRM_IOCTL_MODE_GETCONNECTOR, &c) || c.connection != 1 || !c.count_modes) continue;
			std::vector<drm_mode_modeinfo> modes(c.count_modes);
			std::vector<uint32_t> encoders(c.count_encoders + 1);
			drm_mode_get_connector d = {};
			d.connector_id = id;
			d.modes_ptr = pointer(modes.data());
			d.count_modes = c.count_modes;
			d.encoders_ptr = pointer(encoders.data());
			d.count_encoders = c.count_encoders;
			if(call(fd_, DRM_IOCTL_MODE_GETCONNECTOR, &d)) continue;
			modes.resize(d.count_modes < c.count_modes ? d.count_modes : c.count_modes);
			missing = kMode;
			int best = -1;
			for(size_t i = 0; i < modes.size(); ++i)
			{
				const drm_mode_modeinfo& m = modes[i];
				if(m.hdisplay != width || m.vdisplay != height || (m.flags & DRM_MODE_FLAG_INTERLACE)) continue;
				// 60 Hz: more only costs memory bandwidth.
				if(best < 0 || distance(m) < distance(modes[best])) best = static_cast<int>(i);
			}
			if(best < 0) continue;
			for(uint32_t e = 0; e < d.count_encoders && e < c.count_encoders; ++e)
			{
				drm_mode_get_encoder encoder = {};
				encoder.encoder_id = encoders[e];
				if(call(fd_, DRM_IOCTL_MODE_GETENCODER, &encoder)) continue;
				for(size_t i = 0; i < crtcs.size(); ++i)
					if(encoder.possible_crtcs >> i & 1)
					{
						crtc_ = crtcs[i];
						connector_ = id;
						mode_ = modes[best];
						return kNothing;
					}
			}
		}
		return missing;
	}
	bool become_master()
	{
		return call(fd_, DRM_IOCTL_SET_MASTER, nullptr) == 0;
	}

	bool attach(const std::vector<int>& files, int stride) override
	{
		wait();
		drop();
		{
			std::lock_guard<std::mutex> lock(mutex_);
			error_.clear();
			ok_ = true;
		}
		int e = 0;
		for(int file : files)
		{
			drm_prime_handle p = {};
			p.fd = file;
			const int r = file < 0 ? EBADF : call(fd_, DRM_IOCTL_PRIME_FD_TO_HANDLE, &p);
			if(file >= 0) close(file);
			if(r) e = r;
			else handles_.push_back(p.handle);
		}
		if(e) return fail("taking the picture memory", e);
		for(uint32_t handle : handles_)
		{
			drm_mode_fb_cmd2 f = {};
			f.width = mode_.hdisplay;
			f.height = mode_.vdisplay;
			f.pixel_format = format_;
			f.handles[0] = handle;
			f.pitches[0] = static_cast<uint32_t>(stride);
			if((e = call(fd_, DRM_IOCTL_MODE_ADDFB2, &f))) return fail("making a frame buffer", e);
			pictures_.push_back(f.fb_id);
		}
		return true;
	}
	bool show(int picture) override
	{
		std::unique_lock<std::mutex> lock(mutex_);
		changed_.wait(lock, [this] { return next_ < 0 || !ok_; });
		const bool ok = ok_;
		ok_ = true; // an error is reported once, then the monitor gets another chance
		next_ = picture;
		changed_.notify_all();
		return ok;
	}
	bool wait_free(int picture) override
	{
		std::unique_lock<std::mutex> lock(mutex_);
		changed_.wait(lock, [&] { return !ok_ || (picture != next_ && picture != pending_ && (picture != shown_ || (next_ < 0 && pending_ < 0))); });
		return ok_;
	}
	bool wait() override
	{
		std::unique_lock<std::mutex> lock(mutex_);
		changed_.wait(lock, [this] { return !ok_ || (next_ < 0 && pending_ < 0); });
		return ok_;
	}
	uint32_t sequence() const override { std::lock_guard<std::mutex> lock(mutex_); return sequence_; }
	uint64_t microseconds() const override { std::lock_guard<std::mutex> lock(mutex_); return time_; }
	int refresh_mhz() const override
	{
		return static_cast<int>(mode_.clock * 1000000ull / (static_cast<uint64_t>(mode_.htotal) * mode_.vtotal));
	}
	std::string error() const override { std::lock_guard<std::mutex> lock(mutex_); return error_; }
	const std::string& name() const override { return name_; }
	void set_name(const std::string& name) { name_ = name; }

private:
	static int distance(const drm_mode_modeinfo& m)
	{
		const int d = static_cast<int>(m.vrefresh) - 60;
		return d < 0 ? -d : d;
	}
	bool fail(const char* what, int e)
	{
		std::lock_guard<std::mutex> lock(mutex_);
		error_ = std::string(what) + ": " + strerror(e);
		ok_ = false;
		return false;
	}
	void drop()
	{
		for(uint32_t& id : pictures_) call(fd_, DRM_IOCTL_MODE_RMFB, &id);
		for(size_t i = 0; i < handles_.size(); ++i)
		{
			drm_gem_close c = {};
			c.handle = handles_[i];
			// The same file twice gives the same handle.
			bool again = false;
			for(size_t k = 0; k < i; ++k) again = again || handles_[k] == handles_[i];
			if(!again) call(fd_, DRM_IOCTL_GEM_CLOSE, &c);
		}
		pictures_.clear();
		handles_.clear();
		std::lock_guard<std::mutex> lock(mutex_);
		shown_ = pending_ = next_ = -1; // without a frame buffer the output stops
	}

	void run()
	{
		std::unique_lock<std::mutex> lock(mutex_);
		for(;;)
		{
			changed_.wait(lock, [this] { return stop_ || (next_ >= 0 && ok_); });
			if(stop_) return;
			const bool first = shown_ < 0;
			pending_ = next_;
			next_ = -1;
			changed_.notify_all();
			const uint32_t picture = pictures_[static_cast<size_t>(pending_)];
			lock.unlock();
			const bool ok = first ? start(picture) : flip(picture) && finish();
			lock.lock();
			if(ok) shown_ = pending_;
			pending_ = -1;
			changed_.notify_all();
		}
	}
	// Waits for the GPU and for the monitor's new mode.
	bool start(uint32_t picture)
	{
		drm_mode_crtc c = {};
		c.crtc_id = crtc_;
		c.fb_id = picture;
		c.set_connectors_ptr = pointer(&connector_);
		c.count_connectors = 1;
		c.mode = mode_;
		c.mode_valid = 1;
		if(const int e = call(fd_, DRM_IOCTL_MODE_SETCRTC, &c)) return fail("setting the monitor's mode", e);
		return true;
	}
	bool flip(uint32_t picture)
	{
		drm_mode_crtc_page_flip f = {};
		f.crtc_id = crtc_;
		f.fb_id = picture;
		f.flags = DRM_MODE_PAGE_FLIP_EVENT;
		if(const int e = call(fd_, DRM_IOCTL_MODE_PAGE_FLIP, &f)) return fail("changing the picture", e);
		return true;
	}
	bool finish()
	{
		for(;;)
		{
			pollfd p = { fd_, POLLIN, 0 };
			const int r = poll(&p, 1, 5000);
			if(r < 0 && errno == EINTR) continue;
			if(r <= 0) return fail("waiting for the monitor", r ? errno : ETIMEDOUT);
			alignas(8) char data[1024];
			const ssize_t n = read(fd_, data, sizeof(data));
			if(n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
			if(n <= 0) return fail("reading the monitor's events", n ? errno : EIO);
			for(size_t at = 0; at + sizeof(drm_event) <= static_cast<size_t>(n);)
			{
				drm_event e;
				memcpy(&e, data + at, sizeof(e));
				if(e.length < sizeof(e)) break;
				if(e.type == DRM_EVENT_FLIP_COMPLETE && at + sizeof(drm_event_vblank) <= static_cast<size_t>(n))
				{
					drm_event_vblank v;
					memcpy(&v, data + at, sizeof(v));
					std::lock_guard<std::mutex> lock(mutex_);
					sequence_ = v.sequence;
					time_ = v.tv_sec * 1000000ull + v.tv_usec;
					return true;
				}
				at += e.length;
			}
		}
	}

	int fd_;
	uint32_t format_, crtc_ = 0, connector_ = 0;
	drm_mode_modeinfo mode_ = {};
	std::vector<uint32_t> handles_, pictures_;
	std::string name_;

	// Shared with the thread.
	mutable std::mutex mutex_;
	std::condition_variable changed_;
	int shown_ = -1, pending_ = -1, next_ = -1; // on the monitor, on the way there, after that
	bool ok_ = true, stop_ = false;
	uint32_t sequence_ = 0;
	uint64_t time_ = 0;
	std::string error_;
	std::thread thread_; // last, so that it starts with everything else in place
};

} // namespace

std::unique_ptr<Screen> Screen::open(int width, int height, std::string& error, uint32_t format)
{
	const std::string size = std::to_string(width) + "x" + std::to_string(height);
	const std::string reasons[] = { "", "no monitor offers " + size, "no monitor is connected", "there is no display controller" };
	int best = KmsScreen::kOutputs;
	for(int minor = 0; minor < 64; ++minor)
	{
		const std::string path = "/dev/dri/card" + std::to_string(minor);
		const int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
		if(fd < 0)
		{
			if(errno == EACCES) error = path + ": no permission (root or group video)";
			continue;
		}
		std::unique_ptr<KmsScreen> screen(new KmsScreen(fd, format));
		const int missing = screen->find(width, height);
		if(missing < best) best = missing;
		if(missing) continue;
		if(!screen->become_master())
		{
			error = path + ": another program, such as a desktop, uses the monitor";
			return nullptr;
		}
		screen->set_name(path);
		return std::unique_ptr<Screen>(screen.release());
	}
	if(error.empty() || best != KmsScreen::kOutputs) error = reasons[best];
	return nullptr;
}

} // namespace kvgpu
