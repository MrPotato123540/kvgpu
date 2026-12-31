// SPDX-License-Identifier: Apache-2.0
#include "screen.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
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

class KmsScreen : public Screen
{
public:
	KmsScreen(int fd, uint32_t format) : fd_(fd), format_(format) {}
	~KmsScreen() override
	{
		wait();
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

	bool attach(const int files[2], int stride) override
	{
		wait();
		drop();
		int e = 0;
		for(int i = 0; i < 2; ++i)
		{
			drm_prime_handle p = {};
			p.fd = files[i];
			const int r = files[i] < 0 ? EBADF : call(fd_, DRM_IOCTL_PRIME_FD_TO_HANDLE, &p);
			if(files[i] >= 0) close(files[i]);
			if(r) e = r;
			else handles_[i] = p.handle;
		}
		if(e) return fail("taking the picture memory", e);
		for(int i = 0; i < 2; ++i)
		{
			drm_mode_fb_cmd2 f = {};
			f.width = mode_.hdisplay;
			f.height = mode_.vdisplay;
			f.pixel_format = format_;
			f.handles[0] = handles_[i];
			f.pitches[0] = static_cast<uint32_t>(stride);
			if((e = call(fd_, DRM_IOCTL_MODE_ADDFB2, &f))) return fail("making a frame buffer", e);
			pictures_[i] = f.fb_id;
		}
		return true;
	}
	bool show(int picture) override
	{
		if(!wait()) return false;
		if(!running_)
		{
			// Waits for the GPU and for the monitor's new mode.
			drm_mode_crtc c = {};
			c.crtc_id = crtc_;
			c.fb_id = pictures_[picture];
			c.set_connectors_ptr = pointer(&connector_);
			c.count_connectors = 1;
			c.mode = mode_;
			c.mode_valid = 1;
			if(const int e = call(fd_, DRM_IOCTL_MODE_SETCRTC, &c)) return fail("setting the monitor's mode", e);
			running_ = true;
			return true;
		}
		drm_mode_crtc_page_flip f = {};
		f.crtc_id = crtc_;
		f.fb_id = pictures_[picture];
		f.flags = DRM_MODE_PAGE_FLIP_EVENT;
		if(const int e = call(fd_, DRM_IOCTL_MODE_PAGE_FLIP, &f)) return fail("changing the picture", e);
		pending_ = true;
		return true;
	}
	bool wait() override
	{
		while(pending_)
		{
			pollfd p = { fd_, POLLIN, 0 };
			const int r = poll(&p, 1, 5000);
			if(r < 0 && errno == EINTR) continue;
			if(r <= 0) { pending_ = false; return fail("waiting for the monitor", r ? errno : ETIMEDOUT); }
			alignas(8) char data[1024];
			const ssize_t n = read(fd_, data, sizeof(data));
			if(n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
			if(n <= 0) { pending_ = false; return fail("reading the monitor's events", n ? errno : EIO); }
			for(size_t at = 0; at + sizeof(drm_event) <= static_cast<size_t>(n);)
			{
				drm_event e;
				memcpy(&e, data + at, sizeof(e));
				if(e.length < sizeof(e)) break;
				if(e.type == DRM_EVENT_FLIP_COMPLETE && at + sizeof(drm_event_vblank) <= static_cast<size_t>(n))
				{
					drm_event_vblank v;
					memcpy(&v, data + at, sizeof(v));
					sequence_ = v.sequence;
					time_ = v.tv_sec * 1000000ull + v.tv_usec;
					pending_ = false;
				}
				at += e.length;
			}
		}
		return true;
	}
	uint32_t sequence() const override { return sequence_; }
	uint64_t microseconds() const override { return time_; }
	int refresh_mhz() const override
	{
		return static_cast<int>(mode_.clock * 1000000ull / (static_cast<uint64_t>(mode_.htotal) * mode_.vtotal));
	}
	const std::string& error() const override { return error_; }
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
		error_ = std::string(what) + ": " + strerror(e);
		return false;
	}
	void drop()
	{
		for(int i = 0; i < 2; ++i)
		{
			if(pictures_[i]) call(fd_, DRM_IOCTL_MODE_RMFB, &pictures_[i]);
			drm_gem_close c = {};
			c.handle = handles_[i];
			// The same file twice gives the same handle.
			if(c.handle && !(i && handles_[1] == handles_[0])) call(fd_, DRM_IOCTL_GEM_CLOSE, &c);
		}
		for(int i = 0; i < 2; ++i) pictures_[i] = handles_[i] = 0;
		running_ = false; // without a frame buffer the output stops
	}

	int fd_;
	uint32_t format_, crtc_ = 0, connector_ = 0;
	drm_mode_modeinfo mode_ = {};
	uint32_t handles_[2] = {}, pictures_[2] = {};
	bool running_ = false, pending_ = false;
	uint32_t sequence_ = 0;
	uint64_t time_ = 0;
	std::string error_, name_;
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
