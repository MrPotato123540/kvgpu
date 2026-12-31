// SPDX-License-Identifier: Apache-2.0
// kvgpu-selftest: the first run of the GPU on the board, step by step. Every
// picture is compared with the exact model, which this program runs itself.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#ifdef __linux__
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "../../spec/gen/kvgpu_regs.h"
#include "scenes.h"

using namespace kvgpu;

namespace {

const int kWidth = 1280, kHeight = 720;

const char* const kUsage =
	"usage: kvgpu-selftest [--all | --step T0..T5 ...] [options]\n"
	"  --out FOLDER     log and pictures (default: kvgpu-report)\n"
	"  --backend NAME   drm (the board, default), model or verilator\n"
	"  --memory MB      how much memory T1 copies (default: 64)\n"
	"  --hold SECONDS   how long every picture stays on the monitor (default: 2)\n"
	"  --no-screen      leave the monitor alone\n"
	"Exit code: 0 every step passed, 1 one failed, 2 wrong options.\n";

struct Options
{
	std::vector<int> steps;
	std::string out = "kvgpu-report", backend = "drm";
	size_t memory = 64;
	int hold = 2;
	bool screen = true;
};

FILE* log_file = nullptr;
void say(const char* format, ...)
{
	char text[1024];
	va_list list;
	va_start(list, format);
	vsnprintf(text, sizeof(text), format, list);
	va_end(list);
	fputs(text, stdout);
	fflush(stdout);
	if(log_file)
	{
		// The board may hang in the next step: what is known goes to the disk.
		fputs(text, log_file);
		fflush(log_file);
#ifdef __linux__
		fsync(fileno(log_file));
#endif
	}
}

uint32_t crc32(const void* data, size_t bytes)
{
	uint32_t crc = 0xffffffffu;
	const uint8_t* p = static_cast<const uint8_t*>(data);
	for(size_t i = 0; i < bytes; ++i)
	{
		crc ^= p[i];
		for(int k = 0; k < 8; ++k) crc = crc & 1 ? crc >> 1 ^ 0xedb88320u : crc >> 1;
	}
	return ~crc;
}

typedef std::vector<uint32_t> Picture;
void save(const std::string& path, const Picture& picture)
{
	FILE* f = fopen(path.c_str(), "wb");
	if(!f) { say("  can't write %s: %s\n", path.c_str(), strerror(errno)); return; }
	std::vector<uint8_t> rgb;
	for(uint32_t p : picture) for(int k = 0; k < 24; k += 8) rgb.push_back(static_cast<uint8_t>(p >> k));
	fprintf(f, "P6 %d %d 255\n", kWidth, kHeight);
	fwrite(&rgb[0], 1, rgb.size(), f);
	fclose(f);
}

double seconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Interrupts of the driver so far, over all CPUs. -1: not known.
long long interrupts()
{
	FILE* f = fopen("/proc/interrupts", "r");
	if(!f) return -1;
	long long count = -1;
	char line[1024];
	while(fgets(line, sizeof(line), f))
	{
		const char* p = strchr(line, ':');
		if(!p || !strstr(line, "kvgpu")) continue;
		if(count < 0) count = 0;
		for(++p;;)
		{
			char* end;
			const long long v = strtoll(p, &end, 10);
			if(end == p || (*end != ' ' && *end != '\n')) break;
			count += v;
			p = end;
		}
	}
	fclose(f);
	return count;
}

class SelfTest
{
public:
	explicit SelfTest(const Options& options) : options_(options) {}

	int run()
	{
		backend_ = create_backend(options_.backend);
		if(!backend_)
		{
			say("The backend \"%s\" does not answer.\n", options_.backend.c_str());
			if(options_.backend == "drm") say("Is the bitstream loaded (xmutil loadapp kvgpu)? Does /dev/dri/renderD128 exist, and may this user open it?\n");
			return 1;
		}
		open_screen();
		static const char* const names[] = { "identity and interrupt", "memory", "clearing", "one triangle", "a cube with texture and light", "all scenes" };
		int failed = 0;
		for(int step : options_.steps)
		{
			say("T%d %s\n", step, names[step]);
			step_ = step;
			const double start = seconds();
			bool ok = false;
			switch(step)
			{
			case 0: ok = identity(); break;
			case 1: ok = memory(); break;
			case 2: ok = clearing(); break;
			case 3: ok = scene(0); break;
			case 4: ok = scene(1); break;
			case 5: ok = true; for(int i = 0; i < kSceneCount; ++i) ok = scene(i) && ok; break;
			}
			if(!backend_->error().empty()) { say("  driver or GPU: %s\n", backend_->error().c_str()); ok = false; }
			say("T%d %s (%.1f s)\n", step, ok ? "PASS" : "FAIL", seconds() - start);
			failed += !ok;
			// A later step only repeats the trouble of an earlier one.
			if(!ok) { say("Stopped at the first step that failed.\n"); break; }
		}
		screen_.reset();
		for(const Buffer& b : shown_) if(b.cpu) backend_->release(b);
		return failed ? 1 : 0;
	}

private:
	void open_screen()
	{
#ifdef __linux__
		if(!options_.screen || options_.backend != "drm") return;
		std::string error;
		screen_ = Screen::open(kWidth, kHeight, error);
		if(!screen_) { say("No monitor: %s. The steps run without one.\n", error.c_str()); return; }
		for(Buffer& b : shown_)
			if(!backend_->allocate(kWidth * kHeight * 4, b, true)) { say("No memory for the monitor.\n"); screen_.reset(); return; }
		const int files[2] = { backend_->share(shown_[0]), backend_->share(shown_[1]) };
		if(!screen_->attach(files, kWidth * 4)) { say("Monitor: %s\n", screen_->error().c_str()); screen_.reset(); return; }
		say("Monitor on %s, %d.%02d Hz\n", screen_->name().c_str(), screen_->refresh_mhz() / 1000, screen_->refresh_mhz() % 1000 / 10);
#endif
	}
	void show(const Picture& picture)
	{
#ifdef __linux__
		if(!screen_) return;
		next_ = 1 - next_;
		screen_->wait();
		memcpy(shown_[next_].cpu, &picture[0], picture.size() * 4);
		backend_->end_write(shown_[next_], 0, picture.size() * 4);
		if(!screen_->show(next_)) say("  monitor: %s\n", screen_->error().c_str());
		sleep(static_cast<unsigned>(options_.hold));
#else
		(void)picture;
#endif
	}

	bool identity()
	{
		const uint32_t id = backend_->read_register(KVGPU_REG_ID), version = backend_->read_register(KVGPU_REG_VERSION);
		say("  identity 0x%08x, version %u, capabilities 0x%08x\n", id, version, backend_->read_register(KVGPU_REG_CAPS));
		if(id != 0x4b564750u) { say("  the identity must be 0x4b564750\n"); return false; }
		const long long before = interrupts();
		const uint32_t nothing[2] = { KVGPU_PKT_NOP, KVGPU_PKT_NOP };
		for(int i = 0; i < 100; ++i)
		{
			const uint32_t fence = backend_->submit(nothing, 2);
			if(!fence || !backend_->wait(fence)) { say("  empty list %d did not finish\n", i); return false; }
		}
		const long long after = interrupts();
		say("  100 empty lists done");
		if(after >= 0) say(", %lld interrupts", after - before);
		say("\n");
		return options_.backend != "drm" || after < 0 || after > before;
	}

	// The CPU writes, the GPU copies through its tile memory, the CPU compares.
	bool memory()
	{
		const int width = 640, height = 256;
		const size_t part = static_cast<size_t>(width) * height * 4;
		const size_t bytes = std::max<size_t>(1, options_.memory / 2 * (1 << 20) / part) * part;
		Buffer from, to;
		if(!backend_->allocate(bytes, from, true)) { say("  no memory for %zu bytes\n", bytes); return false; }
		if(!backend_->allocate(bytes, to, true)) { backend_->release(from); say("  no memory for %zu bytes twice\n", bytes); return false; }
		say("  from 0x%010llx to 0x%010llx, %zu KiB\n", static_cast<unsigned long long>(from.gpu), static_cast<unsigned long long>(to.gpu), bytes >> 10);
		if(from.gpu >> 32 || to.gpu >> 32) say("  addresses above 4 GiB are in use\n");
		else say("  no address above 4 GiB: see docs/PETALINUX.md for a boot with the memory of the GPU up there\n");
		bool ok = true;
		static const char* const names[] = { "address pattern", "zeros and ones", "single bits" };
		for(int pattern = 0; pattern < 3 && ok; ++pattern)
		{
			uint32_t* a = reinterpret_cast<uint32_t*>(from.cpu), *b = reinterpret_cast<uint32_t*>(to.cpu);
			const size_t words = bytes / 4;
			auto value = [&](size_t i) -> uint32_t
			{
				if(pattern == 0) { uint32_t v = static_cast<uint32_t>((from.gpu >> 2) + i); v *= 0x9e3779b1u; return v ^ v >> 15; }
				if(pattern == 1) return i / 4 & 1 ? 0xffffffffu : 0;
				return 1u << (i % 31); // moves against the 128 bit words
			};
			for(size_t i = 0; i < words; ++i) { a[i] = value(i); b[i] = ~value(i); }
			backend_->end_write(from, 0, bytes);
			backend_->end_write(to, 0, bytes);
			std::vector<uint32_t> list;
			const uint32_t stride = static_cast<uint32_t>(width) / 4 * 64;
			auto set = [&](uint32_t first, std::initializer_list<uint32_t> v)
			{
				list.push_back(KVGPU_PKT_SET | first << KVGPU_PKT_SET_START_SHIFT | static_cast<uint32_t>(v.size()));
				list.insert(list.end(), v);
			};
			set(KVGPU_ST_TILE_POS, { 0, static_cast<uint32_t>(width) | static_cast<uint32_t>(height) << 16 });
			for(size_t at = 0; at < bytes; at += part)
			{
				set(KVGPU_ST_COLOR_BASE, { static_cast<uint32_t>((from.gpu + at) >> 6), stride });
				list.push_back(KVGPU_PKT_LOAD | 1u << KVGPU_PKT_LOAD_COLOR_SHIFT);
				set(KVGPU_ST_COLOR_BASE, { static_cast<uint32_t>((to.gpu + at) >> 6), stride });
				list.push_back(KVGPU_PKT_STORE | 1u << KVGPU_PKT_STORE_COLOR_SHIFT);
			}
			const double start = seconds();
			const uint32_t fence = backend_->submit(&list[0], list.size());
			if(!fence || !backend_->wait(fence)) { say("  %s: the copy did not finish\n", names[pattern]); ok = false; break; }
			const double time = seconds() - start;
			backend_->begin_read(to, 0, bytes);
			size_t wrong = 0, first = 0;
			uint32_t bits = 0;
			for(size_t i = 0; i < words; ++i)
				if(b[i] != value(i)) { if(!wrong++) first = i; bits |= b[i] ^ value(i); }
			if(wrong)
			{
				say("  %s: %zu of %zu words wrong, first at 0x%010llx: 0x%08x instead of 0x%08x; bits 0x%08x\n", names[pattern], wrong, words,
					static_cast<unsigned long long>(to.gpu + first * 4), b[first], value(first), bits);
				ok = false;
			}
			else say("  %s: correct, %.0f MB/s read and as much written\n", names[pattern], static_cast<double>(bytes) / 1e6 / time);
		}
		backend_->release(from);
		backend_->release(to);
		return ok;
	}

	bool clearing()
	{
		static const struct { const char* name; float color[4]; uint32_t rgb; } colors[] = {
			{ "red", { 1, 0, 0, 1 }, 0x0000ff }, { "green", { 0, 1, 0, 1 }, 0x00ff00 }, { "blue", { 0, 0, 1, 1 }, 0xff0000 }, { "gray", { 0.2f, 0.2f, 0.2f, 1 }, 0x333333 } };
		bool ok = true;
		Context context(*backend_, kWidth, kHeight);
		for(const auto& c : colors)
		{
			context.set_target(nullptr);
			context.clear(Rect{ 0, 0, kWidth, kHeight }, c.color, true, 1);
			Picture got(kWidth * kHeight);
			if(!context.present() || !context.wait_idle()) { say("  %s: not finished\n", c.name); return false; }
			memcpy(&got[0], context.displayed_pixels(), got.size() * 4);
			size_t wrong = 0;
			for(uint32_t p : got) wrong += (p & 0xffffff) != c.rgb;
			say("  %s: %zu pixels wrong\n", c.name, wrong);
			show(got);
			if(wrong) { save(file(c.name, "gpu"), got); ok = false; }
		}
		return ok;
	}

	bool scene(int index)
	{
		Picture got, wanted;
		std::unique_ptr<Backend> model = create_backend("model", 64u << 20);
		if(!model || !render_scene(*model, index, kWidth, kHeight, wanted)) { say("  %s: the model failed\n", kScenes[index].name); return false; }
		backend_->clear_counters();
		const double start = seconds();
		const bool drawn = render_scene(*backend_, index, kWidth, kHeight, got);
		const double time = seconds() - start;
		const uint32_t busy = backend_->read_register(KVGPU_REG_PERF_BUSY);
		if(!drawn) { say("  %s: not finished\n", kScenes[index].name); return false; }
		size_t wrong = 0;
		int largest = 0, left = kWidth, top = kHeight, right = -1, bottom = -1;
		for(int i = 0; i < kWidth * kHeight; ++i)
		{
			int d = 0;
			for(int k = 0; k < 24; k += 8) d = std::max(d, std::abs(static_cast<int>(got[i] >> k & 255) - static_cast<int>(wanted[i] >> k & 255)));
			if(!d) continue;
			++wrong;
			largest = std::max(largest, d);
			left = std::min(left, i % kWidth); right = std::max(right, i % kWidth);
			top = std::min(top, i / kWidth); bottom = std::max(bottom, i / kWidth);
		}
		// Without the unused fourth byte.
		for(Picture* p : { &got, &wanted }) for(uint32_t& v : *p) v &= 0xffffff;
		const uint32_t crc = crc32(&got[0], got.size() * 4), crc_model = crc32(&wanted[0], wanted.size() * 4);
		say("  %-10s CRC %08x, model %08x, GPU busy for %u clocks, %.1f ms with preparation\n", kScenes[index].name, crc, crc_model, busy, time * 1000);
		show(got);
		save(file(kScenes[index].name, "gpu"), got);
		if(!wrong) return true;
		say("  %s: %zu pixels differ, by %d at most, x %d..%d, y %d..%d\n", kScenes[index].name, wrong, largest, left, right, top, bottom);
		save(file(kScenes[index].name, "model"), wanted);
		return false;
	}
	std::string file(const char* name, const char* source) const
	{
		return options_.out + "/T" + std::to_string(step_) + "_" + name + "_" + source + ".ppm";
	}

	Options options_;
	std::unique_ptr<Backend> backend_;
	Buffer shown_[2];
	std::unique_ptr<Screen> screen_;
	int next_ = 0, step_ = 0;
};

} // namespace

int main(int argc, char** argv)
{
	Options o;
	for(int i = 1; i < argc; ++i)
	{
		const std::string a = argv[i];
		const char* value = i + 1 < argc ? argv[i + 1] : "";
		if(a == "--all") for(int s = 0; s < 6; ++s) o.steps.push_back(s);
		else if(a == "--step" && value[0] == 'T' && value[1] >= '0' && value[1] <= '5' && !value[2]) { o.steps.push_back(value[1] - '0'); ++i; }
		else if(a == "--out" && *value) { o.out = value; ++i; }
		else if(a == "--backend" && *value) { o.backend = value; ++i; }
		else if(a == "--memory" && atoi(value) >= 2) { o.memory = static_cast<size_t>(atoi(value)); ++i; }
		else if(a == "--hold" && *value) { o.hold = std::max(0, atoi(value)); ++i; }
		else if(a == "--no-screen") o.screen = false;
		else { fputs(kUsage, a == "--help" ? stdout : stderr); return a == "--help" ? 0 : 2; }
	}
	if(o.steps.empty()) { fputs(kUsage, stderr); return 2; }
#ifdef __linux__
	mkdir(o.out.c_str(), 0755);
#endif
	log_file = fopen((o.out + "/selftest.txt").c_str(), "w");
	if(!log_file) fprintf(stderr, "can't write to %s: %s\n", o.out.c_str(), strerror(errno));
	const int code = SelfTest(o).run();
	if(o.backend == "drm" && log_file)
	{
		// For the report: what the kernel and the board say.
		const std::string system = "{ uname -a; cat /proc/cmdline; grep -i cma /proc/meminfo; dmesg | grep -iE 'kvgpu|cma|fpga|dpsub'; } > '" + o.out + "/system.txt' 2>&1";
		if(::system(system.c_str()) != 0) say("system.txt is not complete (dmesg needs root)\n");
	}
	say("%s\n", code ? "SELF TEST FAILED" : "SELF TEST PASSED");
	if(log_file) fclose(log_file);
	return code;
}
