// SPDX-License-Identifier: Apache-2.0
// The monitor through KMS, the display half of the Linux graphics subsystem.
// The display controller reads the picture straight from the GPU's memory.
#ifndef KVGPU_SCREEN_H
#define KVGPU_SCREEN_H

#include <cstdint>
#include <memory>
#include <string>

namespace kvgpu {

const uint32_t kScreenFormat = 0x34324241; // DRM_FORMAT_ABGR8888: bytes R G B A

class Screen
{
public:
	// The first monitor that has a mode of this size. Null: error says why.
	// format is another one only in tests.
	static std::unique_ptr<Screen> open(int width, int height, std::string& error, uint32_t format = kScreenFormat);
	virtual ~Screen() {}
	// The two pictures as dma-buf files. Closes them, also after an error;
	// negative numbers are an error.
	virtual bool attach(const int files[2], int stride) = 0;
	// Shows a picture from the next vertical blank after the GPU finished it.
	// Returns at once, unless the previous change is still waiting.
	virtual bool show(int picture) = 0;
	// Waits until the last show() has happened. Only then is the other picture
	// no longer on the monitor.
	virtual bool wait() = 0;
	// The vertical blank and the time of the last change.
	virtual uint32_t sequence() const = 0;
	virtual uint64_t microseconds() const = 0;
	virtual int refresh_mhz() const = 0; // thousandths of a hertz
	virtual const std::string& error() const = 0;
	virtual const std::string& name() const = 0;
};

} // namespace kvgpu
#endif
