// SPDX-License-Identifier: Apache-2.0
// Pictures from the GPU's memory on a virtual monitor (vkms), without a copy.
// The monitor's checksums must be those of the pictures that were written.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

#include "kvgpu.h"

using namespace kvgpu;

namespace {

const int kWidth = 1280, kHeight = 720, kStride = kWidth * 4;
const uint32_t kXrgb = 0x34325258; // DRM_FORMAT_XRGB8888: the kernel's vkms has no ABGR8888

int failures = 0;
void check(bool ok, const char* what)
{
	printf("  screen: %s: %s\n", what, ok ? "ok" : "FAILED");
	failures += !ok;
}

uint32_t noise(uint32_t v) { v ^= v >> 16; v *= 0x45d9f3bu; v ^= v >> 16; v *= 0x45d9f3bu; return v ^ v >> 16; }
void paint(uint8_t* memory, uint32_t seed)
{
	uint32_t* p = reinterpret_cast<uint32_t*>(memory);
	for(int y = 0; y < kHeight; ++y)
		for(int x = 0; x < kWidth; ++x) *p++ = noise(static_cast<uint32_t>(y * 8192 + x) + seed * 0x10000000u);
}

// What vkms computes: a plain CRC-32 over 16 bit A R G B of every pixel.
uint32_t checksum(const uint8_t* bytes)
{
	uint32_t table[256], crc = 0;
	for(uint32_t i = 0; i < 256; ++i)
	{
		uint32_t v = i;
		for(int k = 0; k < 8; ++k) v = v & 1 ? v >> 1 ^ 0xedb88320u : v >> 1;
		table[i] = v;
	}
	for(int i = 0; i < kWidth * kHeight; ++i)
		for(int channel : { 3, 2, 1, 0 })
			for(int k = 0; k < 2; ++k)
				crc = crc >> 8 ^ table[(crc ^ (channel == 3 ? 255 : bytes[i * 4 + channel])) & 255];
	return crc;
}

// The checksums that the virtual display controller makes of every frame.
class Monitor
{
public:
	explicit Monitor(const std::string& card)
	{
		const std::string base = "/sys/kernel/debug/dri/" + card.substr(card.find_first_of("0123456789")) + "/crtc-0/crc/";
		const int control = ::open((base + "control").c_str(), O_WRONLY);
		if(control < 0 || write(control, "auto", 4) != 4) printf("no checksums at %s\n", base.c_str());
		close(control);
		file_ = ::open((base + "data").c_str(), O_RDONLY);
	}
	~Monitor() { close(file_); }
	// Checksum of the first frame with a number after this one.
	uint32_t after(uint32_t frame)
	{
		for(;;)
		{
			char line[64] = {};
			unsigned number = 0, crc = 0;
			if(read(file_, line, sizeof(line) - 1) <= 0 || sscanf(line, "%x %x", &number, &crc) != 2) return 0;
			if(number > frame) return crc;
		}
	}

private:
	int file_;
};

} // namespace

int main()
{
	std::string error;
	std::unique_ptr<Backend> backend = create_backend("drm");
	if(!backend) { printf("no kvgpu device\n"); return 1; }
	check(!Screen::open(1234, 567, error, kXrgb) && error == "no monitor offers 1234x567", "a size that no monitor has");
	std::unique_ptr<Screen> screen = Screen::open(kWidth, kHeight, error, kXrgb);
	if(!screen) { printf("no screen: %s\n", error.c_str()); return 1; }
	printf("  screen: %s, %d.%03d Hz\n", screen->name().c_str(), screen->refresh_mhz() / 1000, screen->refresh_mhz() % 1000);
	std::string second;
	check(!Screen::open(kWidth, kHeight, second, kXrgb) && second.find("another program") != std::string::npos, "a second user of the monitor");

	Buffer pictures[3];
	for(Buffer& p : pictures)
		if(!backend->allocate(static_cast<size_t>(kStride) * kHeight, p, true)) return 1;
	const auto share = [&] { std::vector<int> files; for(const Buffer& p : pictures) files.push_back(backend->share(p)); return files; };
	check(!screen->attach({ -1, -1 }, kStride), "no memory");
	check(screen->attach(share(), kStride), "the GPU's memory as frame buffers");

	// Every change waits for the monitor and shows the memory itself.
	paint(pictures[0].cpu, 0);
	backend->end_write(pictures[0], 0, pictures[0].size);
	check(screen->show(0), "the first picture");
	bool same = true, shown = true, order = true;
	uint32_t last = 0;
	for(uint32_t i = 1; i <= 8; ++i)
	{
		Buffer& p = pictures[i & 1];
		paint(p.cpu, i);
		const uint32_t wanted = checksum(p.cpu);
		backend->end_write(p, 0, p.size);
		shown = shown && screen->show(static_cast<int>(i & 1)) && screen->wait();
		if(i > 1) order = order && screen->sequence() > last;
		last = screen->sequence();
		const uint32_t seen = Monitor(screen->name()).after(last + 1);
		if(seen != wanted) printf("  screen: picture %u: %08x instead of %08x\n", i, seen, wanted);
		same = same && seen == wanted;
	}
	check(shown, "8 changes");
	check(order, "one vertical blank or more between two changes");
	check(same, "checksums of the shown pictures");

	// Without drawing, the changes follow the monitor's clock.
	const uint32_t start = screen->sequence();
	const uint64_t start_time = screen->microseconds();
	shown = true;
	for(int i = 1; i <= 60; ++i) shown = shown && screen->show(i & 1);
	shown = shown && screen->wait();
	const uint32_t blanks = screen->sequence() - start;
	const double ms = (screen->microseconds() - start_time) / 1000.0;
	printf("  screen: 60 changes in %u vertical blanks, %.1f ms\n", blanks, ms);
	check(shown && blanks >= 60, "never faster than the monitor");

	// Drawing takes 1.3 vertical blanks. With three pictures the next one starts
	// at once; with two each would last two blanks, 120 for the 60.
	const uint32_t first = screen->sequence();
	auto time = std::chrono::steady_clock::now();
	for(int i = 1; i <= 60; ++i)
	{
		shown = shown && screen->wait_free(i % 3);
		time = std::max(time, std::chrono::steady_clock::now() - std::chrono::milliseconds(5)) + std::chrono::microseconds(21700);
		std::this_thread::sleep_until(time);
		shown = shown && screen->show(i % 3);
	}
	shown = shown && screen->wait();
	printf("  screen: 60 pictures of 21.7 ms in %u vertical blanks\n", screen->sequence() - first);
	check(shown && screen->sequence() - first < 100, "drawing does not wait for the monitor");
	screen.reset();
	for(Buffer& p : pictures) backend->release(p);

	// The way of the engine: the library's own pictures.
	screen = Screen::open(kWidth, kHeight, error, kXrgb);
	check(screen != nullptr, "the monitor is free again");
	if(screen)
	{
		Context context(*backend, kWidth, kHeight);
		check(context.set_screen(std::move(screen)), "a screen for the library");
		bool ok = true;
		for(int i = 0; i < 20; ++i)
		{
			const float color[4] = { i / 20.f, 0.5f, 0.25f, 1 };
			Rect all;
			all.w = kWidth;
			all.h = kHeight;
			context.set_target(nullptr);
			context.clear(all, color, true, 1);
			ok = context.present() && ok;
		}
		check(ok && context.screen()->error().empty() && backend->error().empty(), "20 pictures of the library");
	}
	return failures != 0;
}
