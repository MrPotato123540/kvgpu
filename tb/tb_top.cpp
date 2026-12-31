// SPDX-License-Identifier: Apache-2.0
// The test scenes on the whole GPU in RTL through libkvgpu, compared with the
// model: every pixel of the picture must be the same.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../libkvgpu/tests/scenes.h"
#include "rtl_gpu.h"

int main(int argc, char** argv)
{
	long only = -1;
	for(int i = 1; i < argc; ++i) sscanf(argv[i], "+count=%ld", &only);
	int failures = 0;
	for(int scene = 0; scene < kvgpu::kSceneCount; ++scene)
	{
		if(only >= 0 && only != scene) continue;
		std::vector<uint32_t> picture[2], counters[2];
		const char* const names[2] = { "model", "verilator" };
		if(!getenv("KVGPU_SIM_STALL")) kv::rtl_options.stall = scene % 2 ? 20 : 0;
		uint32_t rtl[15] = {};
		for(int i = 0; i < 2; ++i)
		{
			std::unique_ptr<kvgpu::Backend> backend = kvgpu::create_backend(names[i], 64u << 20);
			if(!kvgpu::render_scene(*backend, scene, 1280, 720, picture[i]))
			{
				printf("%s: %s failed: %s\n", kvgpu::kScenes[scene].name, names[i], backend->error().c_str());
				return 1;
			}
			for(uint32_t r : { KVGPU_REG_PERF_TRI_IN, KVGPU_REG_PERF_TRI_SETUP, KVGPU_REG_PERF_FRAGMENTS, KVGPU_REG_PERF_WRITTEN, KVGPU_REG_PERF_TEXELS })
				counters[i].push_back(backend->read_register(r));
			if(i) for(uint32_t k = 0; k < 15; ++k) rtl[k] = backend->read_register(KVGPU_REG_PERF_CYCLES + 4 * k);
		}
		long different = 0;
		for(size_t i = 0; i < picture[0].size(); ++i) different += picture[0][i] != picture[1][i];
		printf("%-10s %ld of %zu pixels different; busy %u clocks, vertices %u, triangles %u/%u, raster %u, fragments %u, shaded %u, written %u, "
			"texels %u, misses %u, waiting for textures %u, for geometry %u, words read %u, written %u\n", kvgpu::kScenes[scene].name, different, picture[0].size(),
			rtl[1], rtl[2], rtl[3], rtl[4], rtl[5], rtl[6], rtl[7], rtl[8], rtl[9], rtl[10], rtl[11], rtl[12], rtl[13], rtl[14]);
		fflush(stdout);
		const bool same = counters[0][0] == counters[1][0] && counters[0][1] == counters[1][1] && counters[0][3] == counters[1][3];
		if(!same) printf("counters differ: triangles %u %u, set up %u %u, written %u %u\n", counters[0][0], counters[1][0], counters[0][1], counters[1][1], counters[0][3], counters[1][3]);
		failures += different != 0 || !same;
	}
	printf("top: %d scenes failed\n", failures);
	return failures != 0;
}
