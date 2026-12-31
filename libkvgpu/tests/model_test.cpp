// SPDX-License-Identifier: Apache-2.0
// Renders the scenes with the exact model and the double precision reference
// and compares them. usage: model_test [PICTURE_DIRECTORY]
#include <cmath>
#include <cstdio>
#include <string>

#include "scenes.h"

using namespace kvgpu;

static double psnr(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b, int& worst)
{
	double sum = 0;
	worst = 0;
	for(size_t i = 0; i < a.size(); ++i)
		for(int k = 0; k < 24; k += 8)
		{
			const int d = static_cast<int>((a[i] >> k) & 255) - static_cast<int>((b[i] >> k) & 255);
			sum += d * d;
			worst = std::max(worst, std::abs(d));
		}
	return sum == 0 ? 99 : 10 * std::log10(255.0 * 255.0 * 3 * static_cast<double>(a.size()) / sum);
}

static void save(const std::string& path, const std::vector<uint32_t>& picture, int width)
{
	FILE* f = fopen(path.c_str(), "wb");
	if(!f) return;
	fprintf(f, "P6 %d %d 255\n", width, static_cast<int>(picture.size()) / width);
	for(uint32_t p : picture) for(int k = 0; k < 24; k += 8) fputc(static_cast<int>((p >> k) & 255), f);
	fclose(f);
}

int main(int argc, char** argv)
{
	int failures = 0;
	for(int scene = 0; scene < kSceneCount; ++scene)
	{
		std::vector<uint32_t> picture[2];
		uint32_t counters[6] = {};
		const char* names[2] = { "model", "ref" };
		for(int i = 0; i < 2; ++i)
		{
			std::unique_ptr<Backend> backend = create_backend(names[i], 64u << 20);
			if(!render_scene(*backend, scene, 1280, 720, picture[i]))
			{
				printf("%s: %s failed: %s\n", kScenes[scene].name, names[i], backend->error().c_str());
				return 1;
			}
			if(i == 0) for(uint32_t k = 0; k < 6; ++k) counters[k] = backend->read_register(0x88 + 4 * k + (k > 2 ? 4 : 0));
			if(argc > 1) save(std::string(argv[1]) + "/" + kScenes[scene].name + "_" + names[i] + ".ppm", picture[i], 1280);
		}
		int worst;
		const double quality = psnr(picture[0], picture[1], worst);
		printf("%-10s PSNR %.1f dB, largest difference %d; %u vertices, %u triangles, %u fragments, %u shaded, %u written\n",
			kScenes[scene].name, quality, worst, counters[0], counters[2], counters[3], counters[4], counters[5]);
		if(quality < 40) { printf("FAILED: below 40 dB\n"); ++failures; }
	}
	return failures != 0;
}
